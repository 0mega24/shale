# shale — Makefile. Run `make` or `make help` to see the targets.

SHELL         := bash
.SHELLFLAGS   := -euo pipefail -c
.DELETE_ON_ERROR:
.DEFAULT_GOAL := help
MAKEFLAGS     += --warn-undefined-variables --no-builtin-rules --no-print-directory
.SUFFIXES:

# Every build and test runs at low CPU and IO priority, so the desktop stays usable while
# worktrees build. LOWPRIO=0 turns it off (benchmarks).
LOWPRIO ?= 1
ifeq ($(LOWPRIO),1)
$(shell renice -n 19 -p $$PPID >/dev/null 2>&1; ionice -c 3 -p $$PPID >/dev/null 2>&1)
endif
# Use the dev shell when not in it already. CI runs on the host toolchain with DEV=.
IN_NIX_SHELL ?=
ifeq ($(IN_NIX_SHELL),)
DEV ?= nix develop -c
else
DEV ?=
endif

# The host toolchain and the Nix shell never share a build dir.
ifeq ($(IN_NIX_SHELL)$(DEV),)
B ?= build
else
B ?= build-nix
endif
# A real session needs the host GPU drivers, so run does not enter the Nix shell.
ifeq ($(IN_NIX_SHELL),)
RUN_B ?= build
else
RUN_B ?= build-nix
endif

# meson writes its whole environment to testlog.txt, so secrets leave it first. A session that
# run starts keeps them: its programs may need them.
ifeq ($(filter run run-release,$(MAKECMDGOALS)),)
unexport $(filter %_TOKEN %_PASSWORD %_SECRET %_KEY,$(.VARIABLES))
endif

ARGS ?=
# Contracts use the software renderer, here and in CI, so results do not depend on the GPU.
export WLR_RENDERER_FORCE_SOFTWARE ?= 1
# A real session must use the GPU. 'make run WLR_RENDERER_FORCE_SOFTWARE=1' still forces software.
run run-release: WLR_RENDERER_FORCE_SOFTWARE = 0

C_FILES     = git ls-files -z -- 'src/*.[ch]' 'shalec/*.[ch]' 'test/*.[ch]'
SHELL_FILES = git ls-files -z -- '*.sh' .githooks/pre-push contrib/shale-session contrib/shale-doctor contrib/shale-keys
TEST_TIME  ?= 1
MESON_TEST  = meson test -C $(B) -t $(TEST_TIME) --print-errorlogs
LSAN_SUPP   = suppressions=$(CURDIR)/test/support/lsan.supp

# Fail early with a clear message if a tool is missing. Skipped when DEV enters the shell.
need = $(if $(DEV),,@command -v $(1) >/dev/null 2>&1 || { echo "error: '$(1)' not found. Run 'nix develop'."; exit 1; })

.PHONY: help
help: ## Show this help
	@awk 'BEGIN {FS = ":.*?## "; printf "Usage: make <target> [VAR=value]\n\n"} \
	  /^##@/ {printf "\n\033[1m%s\033[0m\n", substr($$0, 5)} \
	  /^[a-zA-Z0-9_.-]+:.*?## / {printf "  \033[36m%-16s\033[0m %s\n", $$1, $$2}' $(MAKEFILE_LIST)

##@ Build
RELEASE = --buildtype=release --force-fallback-for=wlroots-0.20
# With these the steps of test-core take less than half the time. Meson finds gcc-ar for LTO by itself, but the Nix shell names ar.
CORE = -Doptimization=2 -Db_lto=true
# Meson refuses a build dir of another Meson version, so such a dir is set up again. It keeps its options.
# Without build.ninja, the next make repeats a setup that failed: Meson has noted its new version by then.
%/build.ninja: FORCE
	@$(DEV) bash -euc '[ ! -e $@ ] || ! grep -qsF "\"full\": \"$$(meson --version)\"" $*/meson-info/meson-info.json || exit 0; \
	  set -x; rm -f $@; $(if $(filter %-core,$*),AR=gcc-ar) meson setup --reconfigure $* $(if $(findstring release,$*),$(RELEASE)) $(if $(filter %-core,$*),$(CORE))'

.PHONY: FORCE build build-release run run-release promote rollback release clean
build: $(B)/build.ninja ## Debug build (build-nix/, or build/ with DEV=)
	$(DEV) meson compile -C $(B)

build-release: $(B)-release/build.ninja ## Release build with its own pinned wlroots in the binary (build-release/)
	$(DEV) meson compile -C $(B)-release

run: ## Build and start shale: nested in a session, or a DRM session on a TTY (ARGS="--timeout 60")
	$(MAKE) build DEV= B=$(RUN_B)
	scripts/run-session.sh $(RUN_B) $(ARGS)

run-release: ## Same as run, with the release build
	$(MAKE) build-release DEV= B=$(RUN_B)
	scripts/run-session.sh $(RUN_B)-release $(ARGS)

promote: ## Install the release build beside the older ones; the next login starts it
	$(MAKE) build-release DEV= B=$(RUN_B)
	scripts/promote.sh $(RUN_B)-release $$(git describe --always --dirty)

rollback: ## The next login starts the version before; a second rollback undoes this
	scripts/promote.sh --rollback

release: ## Check that this commit is ready for a release, then make its tag (VERSION=X.Y.Z)
	scripts/release.sh "$(VERSION)"

clean: ## Remove every build dir (host and Nix sets)
	rm -rf build build-release build-asan build-cov build-core build-nix build-nix-release build-nix-asan build-nix-cov build-nix-core

##@ Quality
.PHONY: fmt fmt-check comments licenses names includes lint lint-nix lint-actions lint-scripts typos analyze docs-check shell-check
fmt: ## Format C and Nix files
	$(C_FILES) | xargs -0 $(DEV) clang-format -i
	$(DEV) nixfmt flake.nix nix/*.nix site/*.nix site/nix/*.nix

fmt-check: ## Fail if a C file needs formatting (lint-nix checks the Nix format)
	$(call need,clang-format)
	$(C_FILES) | xargs -0 $(DEV) clang-format --dry-run --Werror

comments: ## Definition-block comment rules (docs/STYLE_GUIDE.md)
	$(C_FILES) | xargs -0 $(DEV) python3 scripts/check-comment-blocks.py

# Three files are text that has to stay as it is: the config in the program, a generated one, and one of a test.
licenses: ## Each source file has an SPDX line, also one that is not added yet
	! git grep --untracked -LE '^(//|#|--) SPDX-License-Identifier: ' -- '*.[ch]' '*.py' '*.sh' '*.lua' '*.nix' \
	    '*meson.build' contrib/shale-doctor contrib/shale-keys contrib/shale-session .githooks/pre-push \
	    ':!contrib/init.lua' ':!contrib/reference-config.lua' ':!nix/config-test.lua' | grep .

names: ## Words and verbs in the names of new code (docs/STYLE_GUIDE.md)
	$(DEV) python3 scripts/check-names.py

# The Nix shell puts the wlroots headers on every include path, so the compiler does not see this.
includes: ## core and base without wlroots, and ipc.h, Lua and private wlroots fields only in their folders
	! { git grep -nE '^ *# *include' -- 'src/core/*.[ch]' | grep -vE \
	    '"(internal|model|base/log)\.h"|<(limits|math|stdbool|stddef|stdint|stdlib|string)\.h>'; \
	  git grep -nE '^ *# *include' -- 'src/base/*.[ch]' | grep -vE \
	    '"(geometry|log|process)\.h"|<(errno|limits|math|signal|std[a-z]+|string|time|unistd|sys/(types|wait))\.h>'; \
	  git grep -nE '^ *# *include.*ipc/ipc\.h' -- src ':!src/ipc'; \
	  git grep -nE '^ *# *include.*(lua|lauxlib|lualib|luajit|lua_internal)\.h' -- src ':!src/config'; \
	  git grep -n WLR_PRIVATE -- src ':!src/render' ':!src/output'; \
	  true; } | grep .

# BASE limits clang-tidy and the analyzer to the .c files changed since that ref, and those that include a changed header.
BASE ?=
lint: build lint-nix lint-actions lint-scripts ## clang-tidy without the analyzer, and the linters of Nix, workflows and scripts
	$(call need,clang-tidy)
	$(DEV) scripts/clang-tidy.sh $(B) $(if $(BASE),--changed-since=$(BASE)) --checks=-clang-analyzer-*

analyze: build ## clang-tidy with the Clang static analyzer (BASE=origin/main: changed files only)
	$(call need,clang-tidy)
	$(DEV) env SLICE=$(or $(SLICE),1/1) scripts/clang-tidy.sh $(B) $(if $(BASE),--changed-since=$(BASE))

# The CI container has no Nix tools; flake.nix changes are checked where Nix is.
lint-nix: ## nixfmt, statix (anti-patterns) and deadnix (unused code)
	@$(DEV) bash -euc 'command -v statix >/dev/null || { echo "skip lint-nix: no Nix tools here"; exit 0; }; \
	  nixfmt --check flake.nix nix/*.nix site/*.nix site/nix/*.nix; statix check .; deadnix --fail flake.nix'

lint-actions: ## actionlint (syntax) and zizmor (security) on the workflows
	$(DEV) actionlint
	$(DEV) zizmor --offline --quiet .github/workflows

lint-scripts: ## shellcheck and ruff, for bugs only (.shellcheckrc, ruff.toml)
	$(SHELL_FILES) | xargs -0 $(DEV) shellcheck
	$(DEV) ruff check --no-cache --quiet .

typos: ## Spelling in code and docs
	$(DEV) typos

USERS ?=
docs-check: ## Doc links, code and docs name the same things, no removed name (USERS="../dots": also there)
	$(DEV) python3 scripts/check-docs.py
	$(DEV) python3 scripts/gen-reference.py --check
	$(DEV) bash scripts/check-removed.sh $(USERS)

shell-check: ## bash -n on every shell script
	$(SHELL_FILES) | xargs -0 -n1 $(DEV) bash -n

##@ Tests
# TESTS="NAME ..." runs these in place of the whole suite, SLICE=1/2 the first half of it, for two machines. All
# suites that take long know SLICE, and so does make analyze. TEST_TIME=3: a test may take three times as long, on a slow machine.
TESTS ?=
SLICE ?=
PART = $(subst /, ,$(or $(SLICE),1/1))
.PHONY: test test-unit test-core test-contract test-stress test-touched test-random test-release test-render sanitize sanitize-contract
test: build ## Unit and headless contract suites (about 25 s)
	$(DEV) $(MESON_TEST) --suite shale:unit --suite shale:contract

# In make check it shares the cores with the contracts and clang-tidy, so its time limits are longer by this factor.
test-unit: build ## Unit suite only
	$(DEV) $(MESON_TEST) -t $$((4 * $(TEST_TIME))) --suite shale:unit

test-contract: build ## Headless IPC and protocol contracts only
	$(DEV) $(MESON_TEST) $(or $(TESTS),--suite shale:contract $(if $(SLICE),--slice $(SLICE)))

test-stress: build ## The other seeds of the random walks, on the debug build
	$(DEV) $(MESON_TEST) $(or $(TESTS),--suite shale:stress $(if $(SLICE),--slice $(SLICE)))

test-touched: build ## The contracts that the changes since BASE touch (test/touches)
	names=$$($(DEV) python3 scripts/pick-tests.py $(B) $(or $(BASE),origin/main)); \
	  names=$$(xargs -r -n 1 <<<"$$names" | awk 'NR % $(word 2,$(PART)) == $(word 1,$(PART)) % $(word 2,$(PART))'); \
	  [ -z "$$names" ] || $(DEV) $(MESON_TEST) --no-rebuild --logbase touched $$names

test-random: build ## One random walk on a live shale; SEED=N repeats one that failed
	RANDOM_SEED=$(SEED) $(DEV) $(MESON_TEST) shale:random_session_1

test-release: build-release ## Unit and contract suites on the release build
	$(DEV) meson test -C $(B)-release -t $(TEST_TIME) --print-errorlogs --suite shale:unit --suite shale:contract $(if $(SLICE),--slice $(SLICE))

test-render: build ## Blur render tests (needs a GPU render node)
	$(DEV) $(MESON_TEST) --suite shale:render

# The sanitizers make a test several times slower, so its time limit is longer by this factor.
SAN_TIME = $$((3 * $(TEST_TIME)))
# The shared UBSan beside ASan ignores log_path, which sanitize-contract needs.
SAN_TEST = $(DEV) meson test -C $(B)-asan -t $(SAN_TIME) --print-errorlogs
SAN_OPTIONS = -Db_sanitize=address,undefined -Db_lundef=false -Dc_link_args=-static-libubsan
sanitize: $(B)-asan/build.ninja ## ASan and UBSan build, then the unit suite and a leak check of a whole session
	$(DEV) meson configure $(B)-asan $(SAN_OPTIONS)
	$(DEV) meson compile -C $(B)-asan
	$(if $(TESTS),,LSAN_OPTIONS=$(LSAN_SUPP) $(SAN_TEST) --suite shale:unit)
	LSAN_OPTIONS=$(LSAN_SUPP) ASAN_OPTIONS=halt_on_error=1:verify_asan_link_order=0 $(SAN_TEST) $(or $(TESTS),shale:stream_clients_1)

# Parts of 25 seeds (50,000 steps), each with its own seeds, on all cores. Some faults need more seeds
# than the sanitizers have time for, so an optimized build with the same asserts runs the first 2500.
# Both run 2501 to 2600 too, whose lines name monitors that never come.
every_part = $$((25 * $(word 1,$(PART)) - 24 + $(1))) $$((25 * $(word 2,$(PART)))) $(2)
first_seeds = { seq $(call every_part,0,$(1)); seq $(call every_part,2500,2600); } | xargs -P "$$(nproc)" -n 1
test-core: $(B)-core/build.ninja $(B)-asan/build.ninja ## Random steps of src/core: a million with sanitizers, five million without
	$(DEV) meson compile -C $(B)-core test_core_random
	$(DEV) meson configure $(B)-asan $(SAN_OPTIONS)
	$(DEV) meson compile -C $(B)-asan test_core_cases test_core_random
	$(B)-asan/test/unit/core/test_core_cases
	$(call first_seeds,500) $(B)-asan/test/unit/core/test_core_random 50000
	$(call first_seeds,2500) $(B)-core/test/unit/core/test_core_random 50000

# A report goes to a file in $(SAN_LOGS), so one in any process fails the run, also in one that a test
# does not check (a client, or a shale that a test kills).
SAN_LOGS = $(CURDIR)/$(B)-asan/sanitizer-logs
sanitize-contract: sanitize ## Contracts and the stress suite on the sanitizer build
	rm -rf $(SAN_LOGS) && mkdir -p $(SAN_LOGS)
	status=0; ASAN_OPTIONS=detect_leaks=0:halt_on_error=1:verify_asan_link_order=0:log_path=$(SAN_LOGS)/asan \
	  UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1:log_path=$(SAN_LOGS)/ubsan \
	  $(DEV) meson test -C $(B)-asan -t $(SAN_TIME) --print-errorlogs --suite shale:contract --suite shale:stress $(if $(SLICE),--slice $(SLICE)) \
	  || status=$$?; \
	if [ -n "$$(ls -A $(SAN_LOGS))" ]; then cat $(SAN_LOGS)/*; echo "error: sanitizer reports above"; exit 1; fi; \
	exit $$status

##@ Aggregate
.PHONY: quick check check-full fix
# Aggregates enter the dev shell once: each `nix develop` costs about a second.
quick: ## No-compile checks: format, comments, docs, shell syntax, spelling (seconds)
	$(DEV) $(MAKE) -j --output-sync=target fmt-check comments licenses names includes docs-check shell-check typos

# The merge gate. It reads and tests what differs from BASE; main gets all of it after the merge.
check: ## Merge gate: quick, then build, lint, unit tests, the copied-code cap, and the contracts of what changed since BASE (the pre-push hook runs it)
	$(DEV) $(MAKE) quick
	$(DEV) $(MAKE) -j5 --output-sync=target lint test-unit dupes-check test-touched nix-config BASE=$(or $(BASE),origin/main)

# The nightly runs these targets in jobs side by side, and test/tools/ci_gates.py checks that none is missing there.
check-full: ## All files and all suites: check, contracts, the release build, the analyzer, the sanitizer runs and test-core
	$(DEV) $(MAKE) quick
	$(DEV) $(MAKE) -j3 --output-sync=target lint test-unit dupes-check
	$(DEV) $(MAKE) test-contract
	$(DEV) $(MAKE) test-release
	$(DEV) $(MAKE) -j2 --output-sync=target analyze sanitize-contract
	$(DEV) $(MAKE) test-core
	$(DEV) $(MAKE) size dupes coverage

fix: ## Apply every automatic fix: format, Nix lint fixes
	$(DEV) $(MAKE) fmt
	$(DEV) statix fix .
	$(DEV) deadnix --edit flake.nix
	@echo "Review the changes with 'git diff' before you commit."

##@ Analysis (reports, not gates)
.PHONY: size complexity dupes dupes-check cppcheck coverage iwyu bench compare pictures
# LOWPRIO=0, or other work on the machine changes the numbers more than it must.
bench: build-release ## CPU per frame, and wakeups in an idle minute; ARGS=--effects: GPU per effect (LOWPRIO=0; docs/performance.md)
	$(DEV) scripts/bench.py $(ARGS) $(B)-release

compare: build-release ## shale beside sway and swayfx; ARGS="--gpu /dev/dri/renderD<N>" (LOWPRIO=0; docs/performance.md)
	$(DEV) scripts/compare.py $(ARGS) $(B)-release

pictures: build-release ## Pictures of each effect at five scales into the folder ARGS (docs/performance.md)
	$(DEV) scripts/pictures.py $(B)-release $(ARGS)

size: ## Files and lines per area
	@for area in src shalec test scripts docs; do \
	  printf '%-8s %4s files %6s lines\n' "$$area/" "$$(git ls-files -- "$$area" | wc -l)" \
	    "$$(git ls-files -z -- "$$area" | xargs -0 cat | wc -l)"; \
	done

complexity: ## Functions over 100 lines or cyclomatic complexity 20 (lizard)
	$(DEV) lizard -l c -L 100 -C 20 -w src shalec || true

dupes: ## Duplicated code blocks in src/, shalec/ and test/ (lizard)
	{ $(DEV) lizard -l c -Eduplicate src shalec test || true; } | sed -n '/^Duplicates/,$$p'

dupes-check: ## Copied code in src/ and shalec/ stays under the cap in scripts/dupes-cap
	$(call need,lizard)
	$(DEV) scripts/dupes-check.sh

# The generated protocol headers have many unused inline functions, so only shale files are shown.
cppcheck: build ## cppcheck: warnings and unused functions in src/ and shalec/
	@mkdir -p $(B)/cppcheck
	$(DEV) cppcheck --project=$(B)/compile_commands.json --cppcheck-build-dir=$(B)/cppcheck \
	  --file-filter='src/*' --file-filter='shalec/*' -q -j "$$(nproc)" --inline-suppr \
	  --enable=warning,performance,portability,unusedFunction --suppress=missingIncludeSystem \
	  --template='{file}:{line}: {severity} {id}: {message}' 2>&1 | { grep -E '^(src|shalec)/' || true; }

# Test failures do not stop the report: the lines they reached still count.
coverage: $(B)-cov/build.ninja ## Line coverage of the unit and contract suites (HTML in $(B)-cov/coverage/)
	$(DEV) meson configure $(B)-cov -Db_coverage=true
	$(DEV) meson compile -C $(B)-cov
	find $(B)-cov -name '*.gcda' -delete
	$(DEV) meson test -C $(B)-cov --suite shale:unit --suite shale:contract || true
	@mkdir -p $(B)-cov/coverage
	$(DEV) gcovr -r . --object-directory $(B)-cov --filter src/ --filter shalec/ -j "$$(nproc)" \
	  --html-details $(B)-cov/coverage/index.html --txt $(B)-cov/coverage.txt --print-summary

FILES ?=
iwyu: build ## include-what-you-use suggestions (FILES="src/window/tree_commands.c ..."; default: every C file)
	$(DEV) bash -c 'iwyu_tool.py -p $(B) -j "$$(nproc)" $(or $(FILES),$$(git ls-files "src/*.c" "shalec/*.c")) \
	  -- -Xiwyu --no_fwd_decls $${NIX_CFLAGS_COMPILE:-}'

##@ Dependencies
.PHONY: check-deps
check-deps: ## New wlroots versions, and if the patch is still needed (ARGS=--build compiles with them)
	$(DEV) scripts/check-deps.sh $(ARGS)

##@ Nix
.PHONY: nix-build nix-check nix-config nix-update
nix-build: ## Build the Nix package (result/bin/shale)
	nix build .#default -L

# What the login in the virtual machine depends on. It takes over a minute, the rest some 15 s.
nix-check: ## nix flake check: the package, the modules, the docs site, a NixOS login in a virtual machine
	nix flake check -L

nix-config: ## The modules and their example config, if a file of theirs differs from BASE
	@if git diff --quiet "$$(git merge-base $(or $(BASE),origin/main) HEAD)" -- flake.nix flake.lock nix contrib src/config; then \
	  echo "nix-config: no file of the modules differs from $(or $(BASE),origin/main)"; \
	else nix flake check --no-build && nix build .\#checks.x86_64-linux.config --no-link -L; fi

nix-update: ## Update flake.lock (then run make check)
	nix flake update

##@ Site
.PHONY: site site-dev site-clips site-capture
# A folder of clips for the site, such as a checkout of the branch media. Without it the pages load them from GitHub.
MEDIA ?=
MEDIA_DIR = $(abspath $(patsubst ~/%,$(HOME)/%,$(MEDIA)))
site: ## The docs and demos site into result-site/, for docs.omega24.dev/shale/ (MEDIA=<dir>: these clips at /shale/media/)
	$(if $(MEDIA),nix build --impure -L -o result-site --expr \
	  '((builtins.getFlake "git+file://$(CURDIR)").packages.$${builtins.currentSystem}.docs.override { media = /. + "$(MEDIA_DIR)"; })', \
	  nix build .#docs -L -o result-site)

site-dev: ## Live preview of the site at localhost:4321 (MEDIA=<dir> as for site)
	nix develop .#site -c bash -euc 'cd site; [ -d node_modules ] || npm ci --no-audit --no-fund; node coverage.mjs; node sync.mjs; \
	  $(if $(MEDIA),ln -sfn $(MEDIA_DIR) public/media; export SITE_MEDIA=1;) npx astro dev'

site-capture: build ## Record the real outputs that the site shows (site/outputs/) from a headless shale
	$(DEV) python3 site/capture.py $(B)

site-clips: ## The clips that the site names and that are missing in MEDIA=<dir> (default: the branch media)
	nix develop .#site -c node site/clips.mjs $(MEDIA_DIR)

##@ Housekeeping
.PHONY: hooks prune
hooks: ## Use .githooks (the pre-push hook runs make check)
	git config core.hooksPath .githooks

prune: ## Prune worktrees, then delete branches merged into main
	git worktree prune
	git branch --merged main --format='%(refname:short)' | grep -vx main | xargs -r git branch -d
