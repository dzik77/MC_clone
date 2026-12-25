#pragma once
#include <vector>

struct SplinePoint {
    float noiseValue, heightValue;
};

// A curve through chosen points with straight lines between them. Turns a noise value into a height.
// Add the points in ascending order of noiseValue.
class TerrainSpline {

    private:

    std::vector<SplinePoint> splinePoint;

    public:
    
    TerrainSpline();
    TerrainSpline(std::vector<SplinePoint> points);
    void addPoint(SplinePoint point);
    float evaluateHeight(float noiseValue) const;

};