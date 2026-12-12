gks_example(planar_damped_pendulum planar_damped_pendulum.cpp "Speed = 0.00 m/s"
    "-DARGUMENTS=0" "-DCOUNT_PATTERN=stroke=\"#3d92dd\"" -DCOUNT=0)
gks_example_svg_test(planar_damped_pendulum-arrows planar_damped_pendulum "t = 1.00 s"
    "-DARGUMENTS=25" "-DCOUNT_PATTERN=stroke=\"#3d92dd\"|stroke=\"#c65c45\"" -DCOUNT=2)
