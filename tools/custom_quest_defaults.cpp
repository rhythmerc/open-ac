#include "app/headset.h"
#include "app/drive.h"
#include "app/args_file.h"
#include "app/headset_menu.h"
#include "openac/launcher/session.h"
#include <cassert>
#include <algorithm>
#include <iostream>
using namespace openac;
using namespace openac::app;
int main(){
    const auto d=quest_defaults();
    assert(d.refresh_hz==72 && d.eye_scale==1.25f && d.taa && d.msaa==2 && d.reflection_size==256 && d.reflection_faces==1);
    assert(d.dynamic_resolution && d.dynamic_least==50 && d.space_warp && !d.half_rate && !d.grass && d.anisotropy==4 && !d.record_races);
    assert(d.haptics.motion.steer_push_strength==0.5f && d.haptics.motion.lockup_cue==0.25f && d.haptics.motion.surface_cue==0.23f);
    auto h=d; h.haptics.motion.surface_cue=0.8f; h.haptics.motion.steer_push_strength=0.1f; h.wheel_degrees=90;
    reset_quest_section(h,"reset_wheel"); assert(h.haptics==d.haptics && h.wheel_degrees==d.wheel_degrees);
    auto args=with_headset({},h);
    auto p=player_settings_in(args); assert(p==player_settings_in(with_headset({},d)));
    auto changed=d; changed.grass=true; changed.mirrors=false; changed.taa_sharpen=0; changed.dynamic_least=90; changed.space_warp=false; changed.haptics.motion.surface_cue=0.9f;
    auto lines=with_headset({},changed); auto old=player_settings_in(lines);
    auto view=reset_quest_args(lines,"reset_view",old); auto v=player_settings_in(view);
    assert(v.mirrors==launcher::PlayerSettings::Mirrors::Basic && v.grass && !v.space_warp);
    auto wheel=reset_quest_args(lines,"reset_wheel",old); auto w=player_settings_in(wheel);
    assert(w.motion_haptics==player_settings(d).motion_haptics && w.grass);
    auto picture=reset_quest_args(lines,"reset_picture",old); auto pic=player_settings_in(picture);
    assert(!pic.grass && pic.sharpen && pic.space_warp && pic.min_resolution==50 && pic.mirrors==launcher::PlayerSettings::Mirrors::Off);
    auto value=[](const auto& lines,const std::string& name){auto it=std::find(lines.begin(),lines.end(),name); return it!=lines.end() && it+1!=lines.end()?*(it+1):std::string{};};
    auto changed_args=with_headset({},changed);
    assert(value(changed_args,"--grass")=="on" && value(changed_args,"--reflection-size")=="256");
    auto live=HeadsetMenu::Live{};
    live.reflection_size=512;live.grass=true;live.eye_scale=.7f;live.anisotropy=16;live.record_races=true;
    HeadsetMenu::reset_live(HeadsetMenu::Tab::Display,live);
    assert(live.reflection_size==256 && live.eye_scale==1.25f && !live.grass && live.dynamic_least==50 && live.anisotropy==4 && !live.record_races && live.space_warp);
    live.rain_force=.7f;live.lights_per_tile=4;live.look=light::Look::vanilla();
    HeadsetMenu::reset_live(HeadsetMenu::Tab::Light,live);
    assert(live.look==DriveOptions{}.look && live.rain_force==-1 && live.lights_per_tile==d.lights_per_tile);
    live.light_levels.exposure.strength=0.1f;
    HeadsetMenu::reset_live(HeadsetMenu::Tab::Exposure,live);
    assert(live.light_levels.exposure==DriveOptions{}.light_levels.exposure);
    live.haptics.motion.surface_cue=.9f;
    HeadsetMenu::reset_live(HeadsetMenu::Tab::Wheel,live);
    assert(live.haptics==d.haptics);
    live.hours=14;live.time_speed=60;
    HeadsetMenu::reset_live(HeadsetMenu::Tab::Drive,live);
    assert(live.hours==10 && live.time_speed==0 && live.time_moved);
    live.reflection_size=512;live.grass=true;live.eye_scale=.7f;live.anisotropy=16;live.record_races=true;
    live.hours=14;live.time_speed=60;live.rain_force=.7f;live.look=light::Look::vanilla();
    live.haptics.motion.surface_cue=.9f;live.light_levels.exposure.strength=.1f;
    live.fade_sky=!d.fade_sky;live.splash_reach=9;live.pad_steering.countersteer=.8f;
    live.vibration.amplitude=.1f;
    HeadsetMenu::reset_all(live);
    assert(live.reflection_size==256 && live.eye_scale==1.25f && !live.grass && live.anisotropy==4 && !live.record_races);
    assert(live.hours==10 && live.time_speed==0 && live.time_moved);
    assert(live.look==DriveOptions{}.look && live.light_levels==DriveOptions{}.light_levels && live.rain_force==-1);
    assert(live.haptics==d.haptics && live.fade_sky==d.fade_sky && live.splash_reach==DriveOptions{}.rain.splash_reach);
    assert(live.pad_steering==DriveOptions{}.pad_steering && live.reset_all_requested && live.vibration.stop && live.vibration.amplitude==.5f);
    auto hud_args=with_headset({},d);
    for(bool enabled:{true,false,true,false}) {
        auto h=d; h.debug_hud=enabled;
        hud_args=with_headset(hud_args,h);
        bool reloaded=!enabled;
        for(const auto& arg:hud_args) read_debug_hud_arg(arg,reloaded);
        assert(reloaded==enabled);
        assert(std::count(hud_args.begin(),hud_args.end(),"--debug-hud")==int(enabled));
        assert(std::count(hud_args.begin(),hud_args.end(),"--no-debug-hud")==int(!enabled));
        auto settings=player_settings_in(hud_args);settings.hud=!settings.hud;
        hud_args=with_player_settings(hud_args,settings);
        reloaded=!enabled;
        for(const auto& arg:hud_args) read_debug_hud_arg(arg,reloaded);
        assert(reloaded==enabled);
    }
    live.numbers=true;HeadsetMenu::reset_all(live);assert(!live.numbers);
    const launcher::Session original;
    for(auto weather:{light::WeatherLook::Vanilla,light::WeatherLook::Enhanced}) {
        DriveOptions drive;
        drive.car="cars/w17";drive.skin="44";drive.track="tracks/spa";drive.layout="gp";
        drive.look=light::Look::vanilla();drive.look.filmic=false;
        drive.aids.stability=63;drive.aids.tc_level=4;
        drive.weather="7_heavy_clouds";drive.hours=18;drive.time_speed=60;
        drive.rain.forced=light::RainState{.7f,1,.7f};
        drive.clouds.weather.coverage=weather==light::WeatherLook::Vanilla?0.f:.95f;
        drive.fog_km=1;drive.wind=40;drive.storm=.8f;
        use_weather_look(weather,drive.look,drive.clouds,drive.rain,drive.made);
        reset_pause_weather(drive);
        assert(drive.weather==original.weather && drive.hours==10 && drive.time_speed==0);
        assert(!drive.rain.forced && drive.made && drive.made->cover==original.clouds);
        assert(drive.clouds.weather.coverage==original.clouds && drive.fog_km==original.fog_km);
        assert(drive.wind==original.wind && drive.storm==original.storm);
        assert(drive.look.clouds==light::Look::Clouds::Procedural);
        assert(!drive.look.filmic && !drive.look.lighting_on());
        assert(drive.car=="cars/w17" && drive.skin=="44" && drive.track=="tracks/spa" && drive.layout=="gp");
        assert(drive.aids.stability==63 && drive.aids.tc_level==4);
        const auto saved=with_drive({},drive,false);
        assert(value(saved,"--cloud-cover")=="0.35");
        assert(value(saved,"--weather-look")==original.weather_look);
        DriveOptions reloaded;read_look(saved,reloaded);
        assert(reloaded.made && reloaded.made->cover==original.clouds && !reloaded.rain.forced);
        assert(reloaded.fog_km==original.fog_km && reloaded.wind==original.wind && reloaded.storm==original.storm);
        assert(reloaded.look.clouds==light::Look::Clouds::Procedural);
    }
    std::cout<<"PASS: Quest defaults, section isolation, all five debug tabs, unified reset, Debug HUD ON/OFF reload, and Vanilla/Enhanced weather reset round-trip\n";
}
