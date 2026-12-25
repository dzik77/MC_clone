#include <Game/Settings.hpp>
#include <algorithm>
#include <fstream>
#include <string>

// One "name value" per line. Unknown names are skipped, so files of other versions do no harm.
void Settings::load(const std::filesystem::path& path) {
    std::ifstream file(path);
    std::string name;
    float value;
    while (file >> name >> value) {
        if (name == "field_of_view") fieldOfView = std::clamp(value, 50.0f, 110.0f);
        if (name == "mouse_sensitivity") mouseSensitivity = std::clamp(value, 0.02f, 0.5f);
        if (name == "vsync") hasVsync = value != 0.0f;
        if (name == "fps_limit") fpsLimit = static_cast<int>(std::clamp(value, 0.0f, 500.0f));
        if (name == "brightness") brightness = std::clamp(value, 0.0f, 1.0f);
        if (name == "creepy_events") creepiness = static_cast<int>(std::clamp(value, 0.0f, 2.0f));
        if (name == "map") map = static_cast<int>(std::clamp(value, 0.0f, 2.0f));
        if (name == "ui_scale") uiScale = std::clamp(value, 0.7f, 2.0f);
    }
}

void Settings::save(const std::filesystem::path& path) const {
    std::ofstream(path) << "field_of_view " << fieldOfView << "\nmouse_sensitivity " << mouseSensitivity << "\nvsync " << hasVsync
                        << "\nfps_limit " << fpsLimit << "\nbrightness " << brightness << "\ncreepy_events " << creepiness << "\nmap " << map << "\nui_scale " << uiScale << "\n";
}
