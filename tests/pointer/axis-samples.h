/* Shared synthetic input trace. Axis numbers and fixed values follow wl_pointer.
 * Each frame is one hardware report. A zero delta marks an explicit stop. */
#pragma once
struct rift_test_axis {
    unsigned time, axis, source, direction;
    double delta;
    int v120;
    unsigned frame_end;
};
static const struct rift_test_axis rift_axis_trace[] = {
    {200,0,0,0,15,120,1},                    /* ordinary wheel */
    {210,0,0,1,1.875,15,0}, {211,0,0,1,1.875,15,1}, /* two high-res units in a frame */
    {220,0,1,1,-1.25,0,0}, {220,1,1,0,0.375,0,1}, /* two-finger diagonal */
    {221,0,1,1,0,0,0}, {221,1,1,0,0.125,0,1},
    {222,1,1,0,0,0,1},                     /* horizontal stop */
    {230,0,2,0,0.5,0,1}, {231,0,2,0,0,0,1}, /* continuous source + stop */
    {240,0,0,0,1.875,15,0}, {241,0,0,0,-1.875,-15,1}, /* reversal, NOT a stop */
};
