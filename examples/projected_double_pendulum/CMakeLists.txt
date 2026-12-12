gks_example(projected_double_pendulum projected_double_pendulum.cpp "t = 0.00 s"
    "-DARGUMENTS=0" "-DCOUNT_PATTERN=<path d=" -DCOUNT=15)
gks_example_svg_test(projected_double_pendulum-later projected_double_pendulum
    "t = 1.00 s" "-DARGUMENTS=25")
