//
//  Created by Jay Coggin on 3/7/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <stdint.h>

namespace linterp {

struct Point {
    float x;
    float y;
};

static float getLinearInterp(Point p1, Point p2, float x)
{
    return p1.y + (p2.y - p1.y) * (x - p1.x) / (p2.x - p1.x);
}

// given an array of Point* values (and size), find the two points that the given x value falls between and return the linearly interpolated y value
static float getInterpolatedY(Point const* points, uint16_t numPoints, float x)
{
    if (x < points[0].x) {
        return points[0].y;
    }
    if (x > points[numPoints - 1].x) {
        return points[numPoints - 1].y;
    }
    for (uint16_t i = 0; i < numPoints - 1; i++) {
        if (x >= points[i].x && x <= points[i + 1].x) {
            return getLinearInterp(points[i], points[i + 1], x);
        }
    }
    return 0;
}

}