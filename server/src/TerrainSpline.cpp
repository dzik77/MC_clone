#include "TerrainSpline.hpp"
#include <algorithm>

TerrainSpline::TerrainSpline() {
}

TerrainSpline::TerrainSpline(std::vector<SplinePoint> points) {
    splinePoint = points;
}

void TerrainSpline::addPoint(SplinePoint point) {
    splinePoint.push_back(point);
}

float TerrainSpline::evaluateHeight(float noiseValue) const {

    if (splinePoint.empty()) {
        return 0.0f;
    }
    if (noiseValue <= splinePoint.front().noiseValue) {
        return splinePoint.front().heightValue;
    }
    if (noiseValue >= splinePoint.back().noiseValue) {
        return splinePoint.back().heightValue;
    }

    for (int i = 0; i < splinePoint.size()-1; i++) {
        if (noiseValue >= splinePoint[i].noiseValue && noiseValue <= splinePoint[i+1].noiseValue) {
            float t = (noiseValue - splinePoint[i].noiseValue) / (splinePoint[i+1].noiseValue - splinePoint[i].noiseValue);
            return splinePoint[i].heightValue + t * (splinePoint[i+1].heightValue - splinePoint[i].heightValue);
        }
    }
    return 0.0f;
    
}
