gks_example(hardware_illustrations hardware_illustrations.cpp "Plotter Workstation Group")
gks_example_svg_test(hardware_illustrations-printer hardware_illustrations
    ">Line printer<" "-DARGUMENTS=Printer")
gks_example_svg_test(hardware_illustrations-ramtek hardware_illustrations
    ">Ramtek display<" "-DARGUMENTS=Ramtek")
gks_example_svg_test(hardware_illustrations-hp9000 hardware_illustrations
    ">HP 9000<" "-DARGUMENTS=HP 9000")
