# These link only the core and base libraries, so a call into the compositor is a link error.
core_cases = executable('test_core_cases', files('test_core_cases.c'), dependencies: shale_core_dep)
test('core_cases', core_cases, suite: 'unit')

core_random = executable('test_core_random', files('test_core_random.c'), dependencies: shale_core_dep)
test('core_random', core_random, suite: 'unit')
