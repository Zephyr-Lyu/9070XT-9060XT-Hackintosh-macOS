# depth10

Show / switch the main display between 24-bit (ARGB8888) and 30-bit (ARGB2101010) at the same size and rate.

    clang -fobjc-arc -framework Foundation -framework CoreGraphics depth.m -o depth
    ./depth        # list
    ./depth 30     # 10-bit
    ./depth 24     # 8-bit
