#pragma once

void cinematicChecks() {
    namespace fs=std::filesystem;
    using namespace std::chrono;
    CinematicSettings settings;
    auto now=steady_clock::now();
    check(!settings.bound() && !settings.poll(now),"a missing DLL cannot select the cinematic camera");
    const auto dir=fs::temp_directory_path()/("rzg-camera-"+std::to_string(now.time_since_epoch().count()));
    check(fs::create_directory(dir),"fresh isolated camera fixture");
    const auto ini=dir/"CinematicConversationCameraSF.ini";
    const auto user=dir/"CinematicConversationCameraSF_user.ini";
    auto stamp=fs::file_time_type::clock::now();
    const auto put=[&](const fs::path& file,const char* text) {
        std::ofstream out(file,std::ios::binary);
        out<<text;
        out.close();
        check(out.good(),"wrote the synthetic camera settings");
        fs::last_write_time(file,stamp+=seconds(2));
    };
    const auto refresh=[&](bool changed,bool expected) {
        now+=seconds(1);
        check(settings.poll(now)==changed && settings.enabled==expected,"camera ownership follows the loaded settings");
    };
    settings.bind(dir/"CinematicConversationCameraSF.dll");
    check(settings.bound() && settings.enabled,"loaded plugin owns the camera by default");
    put(ini,"[General]\r\nbEnabled=1\r\n[Director]\r\nsPreset=Nebula\r\n[SceneFilming]\r\nfListenRange=12\r\n");
    put(user,"; transient EVA option\n[Debug]\nbFixFirstPersonBodyPlayer=0\n");
    refresh(false,true);
    put(user,"\xEF\xBB\xBF[General]\r\nbEnabled = 0 ; disabled\r\n[Debug]\r\nbEnabled=1\r\n");
    check(!settings.poll(now+milliseconds(100)) && settings.enabled,"avoid repeated reads while rendering");
    refresh(true,false);
    refresh(false,false);
    put(ini,"[General]\nbEnabled=0\n");
    put(user,"[General]\nbEnabled=1\n[Camera]\nbGameCameraInScenes=1\n");
    const auto written=fs::last_write_time(user);
    refresh(true,true);
    check(fs::last_write_time(user)==written,"preserve camera mod settings file");
    fs::remove(user);
    refresh(true,false);
    put(user,"[General]\n; bEnabled=1\n[Debug]\nbDirector=0\n");
    refresh(false,false);
    fs::remove(ini);
    refresh(true,true);
    fs::remove(user);
    fs::remove(dir);
}
