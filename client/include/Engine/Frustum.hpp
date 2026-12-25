#pragma once
#include <glm/glm.hpp>
#include <array>

// The part of the world the camera sees: a pyramid without its tip, bounded by six planes.
class Frustum {
    public:

        // The planes can be read straight from the matrix: a point is visible when its x, y and z after
        // the multiplication lie between -w and w, and each of these six conditions is a plane.
        explicit Frustum(const glm::mat4& viewProjection) {
            const glm::mat4 rows = glm::transpose(viewProjection);
            for (int axis = 0; axis < 3; axis++) {
                planes[axis * 2] = rows[3] + rows[axis];
                planes[axis * 2 + 1] = rows[3] - rows[axis];
            }
        }

        // False only when the box is surely outside. A box near a corner of the view can pass although
        // it is not visible; that costs a little time and never a missing piece of the world.
        bool mayContain(glm::vec3 lowest, glm::vec3 highest) const {
            for (const glm::vec4& plane : planes) {
                // The corner of the box that lies furthest on the inner side of the plane
                const glm::vec3 corner(plane.x > 0 ? highest.x : lowest.x, plane.y > 0 ? highest.y : lowest.y, plane.z > 0 ? highest.z : lowest.z);
                if (glm::dot(glm::vec3(plane), corner) + plane.w < 0) return false;
            }
            return true;
        }

    private:

        std::array<glm::vec4, 6> planes;
};
