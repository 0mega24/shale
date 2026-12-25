# SPDX-License-Identifier: BSD-2-Clause
# These link only the core and base libraries, so a call into the compositor is a link error.
core_cases = executable('test_core_cases', files('test_core_cases.c'), dependencies: shale_core_dep)
test('core_cases', core_cases, suite: 'unit')

core_random = executable('test_core_random', files('test_core_random.c'), dependencies: shale_core_dep,
  override_options: ['optimization=' + (get_option('optimization') == '0' ? '2' : get_option('optimization'))])
# A test for each seed, side by side: together they take over a minute with sanitizers on a busy CI host.
foreach seed : range(1, 21)
  test('core_random_@0@'.format(seed), core_random, args: ['2000', seed.to_string()], suite: 'unit', timeout: 120)
endforeach
