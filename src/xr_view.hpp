#pragma once

#include "math.hpp"
#include "cockpit.hpp"

namespace fz {
// The driver's seat is fixed in the car. OpenXR's local reference space is
// placed there once, preserving subsequent lean, gaze and interocular distance.
class SeatedView {
public:
    bool ready() const { return calibrated; }
    std::array<float,2> seatRightXZ() const { return {origin[0],origin[2]}; }

    std::array<float,2> wheelHub(int model) const {
        const auto& finish=cabinFinish(cabinForCar(model).trim);
        return {origin[12]*origin[0]+origin[14]*origin[2],origin[13]+finish.wheelHubY()};
    }

    void recenter(const XrPosef& head) {
        const auto m = avp::poseMatrix(head);
        // Keep seated height and heading, allowing pitch/roll to remain tracked.
        const float yaw = std::atan2(m[8],m[10]);
        origin = avp::multiply(avp::translation(head.position.x,head.position.y,head.position.z),
                               avp::rotation(yaw));
        calibrated = true;
    }

    avp::Matrix stageFromWorld(const Camera& seat) const {
        // Game forward is +Z. OpenXR forward is -Z. Reflect this axis once,
        // keeping a rightward head movement on the driver's right.
        const avp::Matrix worldFromSeat{
            seat.right.x,seat.right.y,seat.right.z,0,
            seat.up.x,seat.up.y,seat.up.z,0,
            -seat.forward.x,-seat.forward.y,-seat.forward.z,0,
            seat.eye.x,seat.eye.y,seat.eye.z,1};
        return avp::multiply(origin,avp::inverseRigid(worldFromSeat));
    }

    Camera headCamera(const Camera& seat, const XrPosef& head) const {
        const auto worldFromHead=avp::multiply(avp::inverseRigid(stageFromWorld(seat)),avp::poseMatrix(head));
        return {{worldFromHead[12],worldFromHead[13],worldFromHead[14]},
                {worldFromHead[0],worldFromHead[1],worldFromHead[2]},
                {worldFromHead[4],worldFromHead[5],worldFromHead[6]},
                {-worldFromHead[8],-worldFromHead[9],-worldFromHead[10]},seat.aspect,seat.slope};
    }

    avp::Matrix projection(const Camera& seat, const XrView& eye) const {
        const auto view = avp::multiply(avp::inverseRigid(avp::poseMatrix(eye.pose)),stageFromWorld(seat));
        return avp::multiply(avp::projection(eye.fov,.06f,1700.f),view);
    }

    avp::Matrix projectionForSeat(const XrView& eye) const {
        const auto stageFromSeat=avp::multiply(origin,avp::scaling(1.f,1.f,-1.f));
        const auto view=avp::multiply(avp::inverseRigid(avp::poseMatrix(eye.pose)),stageFromSeat);
        return avp::multiply(avp::projection(eye.fov,.06f,1700.f),view);
    }

private:
    bool calibrated{};
    avp::Matrix origin = avp::identity;
};
}
