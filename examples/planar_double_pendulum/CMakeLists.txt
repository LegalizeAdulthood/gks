gks_example(planar_double_pendulum planar_double_pendulum.cpp "t = 0.00 s"
    "-DARGUMENTS=0"
    "-DCOUNT_PATTERN=fill=\"#2693a3\"|fill=\"#df8051\"" -DCOUNT=2)
gks_example_svg_test(planar_double_pendulum-later planar_double_pendulum
    "t = 1.00 s" "-DARGUMENTS=25")
