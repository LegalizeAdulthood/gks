gks_example(gks_exhibition gks_exhibition.cpp "<image|shape-rendering=\"crispEdges\"")
gks_example_svg_test(gks_exhibition-car gks_exhibition "Car illustration" "-DARGUMENTS=Car")
gks_example_svg_test(gks_exhibition-draw gks_exhibition "stroke-width=\"2\"" "-DARGUMENTS=Draw")
gks_example_svg_test(gks_exhibition-cell-studies gks_exhibition
    "20 by 20 cells" "-DARGUMENTS=Cells"
    "-DCOUNT_PATTERN=<(image |g shape-rendering=\"crispEdges\")" -DCOUNT=3)
