#pragma once

#include <vector>

namespace fz {
struct Car;
class Mayhem;

class Nitro {
public:
    float charge{1.f};
    bool active{};
    int chain{};
    const char* notice{};
    float noticeTime{};
    bool engage(bool requested, float dt);
    void update(const Car&,const Mayhem&,float oldX,float oldZ,float dt,
                int takedowns,int wallCrashes,int burnoutPoints);
    void interrupt();
    bool chaining() const { return active && fullStart; }
    float chainProgress() const;
private:
    bool fullStart{}, exhausted{};
    float spent{}, bank{};
    std::vector<bool> passed;
    void earn(float amount,const char* label);
};
}
