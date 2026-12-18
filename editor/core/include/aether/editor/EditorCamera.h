#pragma once

#include <aether/math/Mat4.h>
#include <aether/math/Quat.h>
#include <aether/math/Vec.h>

namespace aether::editor
{

// The Scene view's own camera (not a Camera component): it orbits a pivot point, Unity style.
//   Right mouse drag: look around; with W A S D Q E held: fly.
//   Middle mouse drag: pan. Alt + left drag: orbit the pivot. Mouse wheel: move towards the pivot.
//   F: frame the selection.
class EditorCamera
{
public:
    EditorCamera();

    Vec3 GetPosition() const;
    Vec3 GetPivot() const { return m_pivot; }
    Quat GetRotation() const;
    Vec3 GetForward() const;
    Vec3 GetRight() const;
    Vec3 GetUp() const;
    f32 GetDistance() const { return m_distance; }
    f32 GetYaw() const { return m_yaw; }
    f32 GetPitch() const { return m_pitch; }
    f32 GetFieldOfView() const { return m_fieldOfView; } // vertical, radians

    Mat4 GetViewMatrix() const;
    Mat4 GetProjectionMatrix(f32 aspect) const;

    // Places the camera at `position` looking at `target`.
    void LookAt(Vec3 position, Vec3 target);

    // Mouse deltas in pixels.
    void Look(Vec2 mouseDelta);  // turns in place (the pivot moves with the view)
    void Orbit(Vec2 mouseDelta); // turns around the pivot
    void Pan(Vec2 mouseDelta, f32 viewportHeight);
    // Positive steps move closer.
    void Zoom(f32 wheelSteps);
    // `move` in camera space: x right, y up, z forward; scaled by the fly speed and dt.
    void Fly(Vec3 move, f32 dt, bool fast);
    // Frames a sphere: the pivot goes to its centre and the distance fits it in the view.
    void Frame(Vec3 center, f32 radius);

    f32 lookSensitivity = 0.004f; // radians per pixel
    f32 flySpeed = 5.0f;          // units per second
    f32 nearClip = 0.05f;
    f32 farClip = 2000.0f;

private:
    Vec3 m_pivot;
    f32 m_distance = 8.0f;
    f32 m_yaw = 0.0f;   // radians about +Y
    f32 m_pitch = 0.0f; // radians about +X, clamped short of straight up and down
    f32 m_fieldOfView;
};

} // namespace aether::editor
