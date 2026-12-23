#pragma once

#include <esp_camera.h>

class CameraManager {
public:
    bool begin();
    void sleep();
    camera_fb_t* captureJpeg(int warmupFrames = 3);
    void releaseFrame(camera_fb_t* fb);

private:
    bool initialized_ = false;
};
