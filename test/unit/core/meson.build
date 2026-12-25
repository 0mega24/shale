# SPDX-License-Identifier: BSD-2-Clause
# These link only the core and base libraries, so a call into the compositor is a link error.
core_cases = executable('test_core_cases', files('test_core_cases.c'), dependencies: shale_core_dep)
test('core_cases', core_cases, suite: 'unit')

core_random = executable('test_core_random', files('test_core_random.c'), dependencies: shale_core_dep)
# Side by side: with sanitizers 10 of the 20 seeds take up to 80 s on a busy CI runner. A seed is 2000 steps.
foreach first_seed : ['1', '6', '11', '16']
  test('core_random_' + first_seed, core_random, args: ['10000', first_seed], suite: 'unit')
endforeach
