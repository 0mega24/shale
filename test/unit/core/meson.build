# SPDX-License-Identifier: BSD-2-Clause
# These link only the core and base libraries, so a call into the compositor is a link error.
core_cases = executable('test_core_cases', files('test_core_cases.c'), dependencies: shale_core_dep)
test('core_cases', core_cases, suite: 'unit')

core_random = executable('test_core_random', files('test_core_random.c'), dependencies: shale_core_dep)
# Side by side: with sanitizers one run of all 20 seeds takes 30 s on a CI runner. A seed is 2000 steps.
foreach first_seed : ['1', '11']
  test('core_random_' + first_seed, core_random, args: ['20000', first_seed], suite: 'unit')
endforeach
