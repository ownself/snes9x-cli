// Agent frontend; distributed under the repository's Snes9x LICENSE.
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>
#include <string>
#include <cstdarg>
#include <io.h>
#include <fcntl.h>
#include "libretro.h"
#include "snes9x.h"
#include "memmap.h"
#include "ppu.h"
#include <array>
#include <map>
using json = nlohmann::json;
namespace fs = std::filesystem;
static bool loaded = false;
static uint64_t frame = 0;
static std::vector<uint8_t> pixels;
static unsigned width = 0, height = 0;
static retro_pixel_format pixel_format = RETRO_PIXEL_FORMAT_0RGB1555;
static std::array<uint16_t,2> buttons{};
static std::string rom_hash;
static std::map<std::string,std::string> options={{"snes9x_region","auto"},{"snes9x_overscan","auto"},{"snes9x_randomize_memory","disabled"},{"snes9x_up_down_allowed","disabled"}};
static bool options_dirty=false;
static void log_message(retro_log_level, const char* fmt, ...) {
    va_list args; va_start(args, fmt); vfprintf(stderr, fmt, args); va_end(args);
}
static bool environment(unsigned cmd, void* data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        static_cast<retro_log_callback*>(data)->log = log_message; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        pixel_format = *static_cast<retro_pixel_format*>(data);
        return pixel_format != RETRO_PIXEL_FORMAT_XRGB8888;
    case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE: *static_cast<int*>(data) = 3; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *static_cast<bool*>(data) = options_dirty; options_dirty=false; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto* v=static_cast<retro_variable*>(data);auto it=options.find(v->key);
        if(it==options.end()) return false;v->value=it->second.c_str();return true;
    }
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *static_cast<const char**>(data) = "."; return true;
    case RETRO_ENVIRONMENT_SET_GEOMETRY:
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS: return true;
    default: return false;
    }
}
static void video(const void* data, unsigned w, unsigned h, size_t pitch) {
    if (!data) return;
    width = w; height = h; pixels.resize(size_t(w)*h*3);
    for(unsigned y=0;y<h;y++) for(unsigned x=0;x<w;x++) {
        uint16_t v; memcpy(&v, static_cast<const uint8_t*>(data)+y*pitch+x*2,2);
        unsigned r = pixel_format == RETRO_PIXEL_FORMAT_RGB565 ? (v>>11)&31 : (v>>10)&31;
        unsigned g = pixel_format == RETRO_PIXEL_FORMAT_RGB565 ? (v>>5)&63 : (v>>5)&31;
        unsigned b = v&31; size_t i=(size_t(y)*w+x)*3;
        pixels[i]=uint8_t(r*255/31); pixels[i+1]=uint8_t(g*255/(pixel_format==RETRO_PIXEL_FORMAT_RGB565?63:31)); pixels[i+2]=uint8_t(b*255/31);
    }
}
static void poll() {}
static int16_t input(unsigned port, unsigned device, unsigned, unsigned id) {
    if(port>=2 || device!=RETRO_DEVICE_JOYPAD) return 0;
    if(id==RETRO_DEVICE_ID_JOYPAD_MASK) return int16_t(buttons[port]);
    return id<16 ? (buttons[port]>>id)&1 : 0;
}
static std::vector<int16_t>* captured_audio = nullptr;
static size_t audio(const int16_t* samples, size_t count) {
    if (captured_audio && count) captured_audio->insert(captured_audio->end(), samples, samples + count * 2);
    return count;
}
static void audio_single(int16_t left, int16_t right) {
    const int16_t samples[] = {left, right};
    audio(samples, 1);
}
struct Error : std::runtime_error { std::string code; Error(std::string c,std::string m):runtime_error(m),code(c){} };
#include "files.hpp"
static void require_rom() { if(!loaded) throw Error("NO_ROM","Load a ROM first"); }
static json status() { return {{"loaded",loaded},{"frame",frame},{"paused",true},{"width",width},{"height",height},{"rom_sha256",rom_hash},{"buttons",buttons},{"region",loaded?(retro_get_region()==RETRO_REGION_NTSC?"ntsc":"pal"):"unknown"}}; }
static std::vector<uint8_t> memory_bytes(const std::string& space) {
    if(space=="wram")return {Memory.RAM,Memory.RAM+128*1024};
    if(space=="vram")return {Memory.VRAM,Memory.VRAM+64*1024};
    if(space=="oam")return {PPU.OAMData,PPU.OAMData+544};
    if(space=="cgram") {std::vector<uint8_t> b;for(auto v:PPU.CGDATA){b.push_back(uint8_t(v));b.push_back(uint8_t(v>>8));}return b;}
    if(space=="sram"){auto n=retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);return {Memory.SRAM,Memory.SRAM+n};}
    throw Error("INVALID_ARGUMENT","Unknown physical memory space");
}
static fs::path output_path(const json& q){return fs::u8path(q.at("path").get<std::string>());}
static uint64_t bounded(const json& q,const char* key,uint64_t max,uint64_t fallback=0) {
    if(!q.contains(key))return fallback;
    const auto& v=q.at(key);
    if(!v.is_number_integer() || (!v.is_number_unsigned() && v.get<int64_t>()<0))throw Error("INVALID_ARGUMENT",std::string(key)+" must be a nonnegative integer");
    auto n=v.get<uint64_t>();if(n>max)throw Error("OUT_OF_RANGE",std::string(key)+" exceeds limit");return n;
}
#include "debugger.hpp"
#include "audio_capture.hpp"
static bool read_request(std::string& line,bool& oversized) {
    line.clear();oversized=false;char c;bool any=false;
    while(std::cin.get(c)){any=true;if(c=='\n')break;if(line.size()<1024*1024)line+=c;else oversized=true;}
    return any;
}
static json execute(const json& q, bool& quit) {
    const auto cmd=q.at("command").get<std::string>();
    if(cmd=="status") return status();
    if(cmd.rfind("debug.",0)==0 || cmd=="address.resolve" || cmd=="memory.write")return debug_command(cmd,q);
    if(cmd=="capabilities") return {{"protocol_version",1},{"version","0.4.0"},{"physical_wram_watch",true},{"audio_capture",true},{"commands",{"status","capabilities","rom.load","emulation.step","emulation.reset","input.set","video.capture","audio.capture","state.save","state.load","config.get","config.set","memory.read","memory.export","sram.save","sram.load","debug.registers","debug.configure","debug.disassemble","debug.run","address.resolve","memory.write","quit"}},{"memory_spaces",{{"wram",131072},{"vram",65536},{"cgram",512},{"oam",544},{"sram",loaded?retro_get_memory_size(RETRO_MEMORY_SAVE_RAM):0}}},{"max_step_frames",36000}};
    if(cmd=="audio.capture") return capture_audio(q);
    if(cmd=="config.get")return {{"options",options},{"policy","Changes only before loading a ROM"}};
    if(cmd=="config.set") {
        if(loaded)throw Error("INVALID_STATE","Change configuration before loading a ROM");
        auto key=q.at("key").get<std::string>(),value=q.at("value").get<std::string>();
        const std::map<std::string,std::vector<std::string>> allowed={{"snes9x_region",{"auto","ntsc","pal"}},{"snes9x_overscan",{"auto","enabled","disabled"}}};
        auto it=allowed.find(key);if(it==allowed.end() || std::find(it->second.begin(),it->second.end(),value)==it->second.end())throw Error("INVALID_ARGUMENT","Unsupported configuration key/value");
        options[key]=value;options_dirty=true;return {{"options",options}};
    }
    if(cmd=="quit") {quit=true;return {{"exiting",true}};}
    if(cmd=="rom.load") {
        auto path=fs::u8path(q.at("path").get<std::string>());
        std::ifstream file(path,std::ios::binary|std::ios::ate);
        if(!file) throw Error("FILE_ERROR","Cannot open ROM");
        auto size=file.tellg();
        if(size<32768 || size>16*1024*1024) throw Error("INVALID_ROM","ROM must be between 32 KiB and 16 MiB");
        std::vector<uint8_t> bytes(static_cast<size_t>(size)); file.seekg(0); file.read(reinterpret_cast<char*>(bytes.data()),size);
        if(!file) throw Error("FILE_ERROR","Cannot read ROM");
        if(loaded) retro_unload_game(); loaded=false; frame=0; pixels.clear();width=height=0;buttons={};rom_hash=hash_bytes(bytes);clear_debug_runtime();
        retro_game_info game={"agent.sfc",bytes.data(),bytes.size(),nullptr};
        loaded=retro_load_game(&game);
        if(!loaded) throw Error("INVALID_ROM","Core rejected ROM");
        return status();
    }
    if(cmd=="emulation.reset") {require_rom();clear_debug_runtime();retro_reset();frame=0;buttons={};pixels.clear();width=height=0;return status();}
    if(cmd=="input.set") {
        require_rom();auto port=bounded(q,"port",2,1);if(!port)throw Error("OUT_OF_RANGE","port must be 1 or 2");
        static const std::array<std::string,12> names={"B","Y","SELECT","START","UP","DOWN","LEFT","RIGHT","A","X","L","R"};
        uint16_t mask=0;for(const auto& item:q.at("buttons").get<std::vector<std::string>>()) {
            auto it=std::find(names.begin(),names.end(),item);if(it==names.end())throw Error("INVALID_ARGUMENT","Unknown button: "+item);mask|=uint16_t(1u<<std::distance(names.begin(),it));
        }
        if((mask&0x30)==0x30 || (mask&0xc0)==0xc0)throw Error("INVALID_ARGUMENT","Opposite directions are not allowed");
        buttons[port-1]=mask;return {{"buttons",buttons}};
    }
    if(cmd=="memory.read" || cmd=="memory.export") {
        require_rom();auto bytes=memory_bytes(q.at("space").get<std::string>());
        auto offset=bounded(q,"offset",bytes.size()),length=bounded(q,"length",bytes.size(),bytes.size()-offset);
        if(length>bytes.size()-offset)throw Error("OUT_OF_RANGE","Requested range exceeds memory space");
        std::vector<uint8_t> part(bytes.begin()+offset,bytes.begin()+offset+length);
        if(cmd=="memory.export"){write_file(output_path(q),part,q.value("overwrite",false));return {{"path",q.at("path")},{"length",length},{"sha256",hash_bytes(part)}};}
        if(length>65536)throw Error("OUT_OF_RANGE","Inline reads limited to 65536 bytes; use memory.export");
        return {{"offset",offset},{"length",length},{"bytes",part}};
    }
    if(cmd=="video.capture") {
        require_rom();if(pixels.empty())throw Error("NO_FRAME","Run at least one frame before capturing");
        auto format=q.value("format",std::string("png"));if(format!="png" && format!="rgb")throw Error("INVALID_ARGUMENT","format must be png or rgb");
        write_file(output_path(q),format=="png"?png_rgb(pixels,width,height):pixels,q.value("overwrite",false));
        return {{"path",q.at("path")},{"width",width},{"height",height},{"format",format},{"pixel_sha256",hash_bytes(pixels)}};
    }
    if(cmd=="sram.save" || cmd=="sram.load") {
        require_rom();auto bytes=memory_bytes("sram");
        if(cmd=="sram.save")write_file(output_path(q),bytes,q.value("overwrite",false));
        else {auto b=read_file(output_path(q),bytes.size());if(b.size()!=bytes.size())throw Error("INVALID_STATE","SRAM size mismatch");memcpy(Memory.SRAM,b.data(),b.size());}
        return {{"length",bytes.size()}};
    }
    if(cmd=="state.save") {
        require_rom();std::vector<uint8_t> core(retro_serialize_size());if(!retro_serialize(core.data(),core.size()))throw Error("STATE_ERROR","Core serialization failed");
        json state={{"format","snes9x-agent-state-1"},{"rom_sha256",rom_hash},{"options",options},{"frame",frame},{"buttons",buttons},{"width",width},{"height",height},{"pixels",json::binary(pixels)},{"core",json::binary(core)}};
        write_file(output_path(q),json::to_cbor(state),q.value("overwrite",false));return {{"frame",frame},{"path",q.at("path")}};
    }
    if(cmd=="state.load") {
        require_rom();auto state=json::from_cbor(read_file(output_path(q),32*1024*1024));
        if(state.at("format")!="snes9x-agent-state-1" || state.at("rom_sha256")!=rom_hash || state.at("options")!=json(options))throw Error("INVALID_STATE","State ROM, configuration or format mismatch");
        auto f=state.at("frame").get<uint64_t>();auto b=state.at("buttons").get<std::array<uint16_t,2>>();
        auto w=state.at("width").get<unsigned>(),h=state.at("height").get<unsigned>();auto image=state.at("pixels").get_binary();auto core=state.at("core").get_binary();
        if(w>1024 || h>1024 || image.size()!=size_t(w)*h*3 || core.size()!=retro_serialize_size())throw Error("INVALID_STATE","Invalid state dimensions or core size");
        if(!retro_unserialize(core.data(),core.size()))throw Error("STATE_ERROR","Core rejected state");
        frame=f;buttons=b;width=w;height=h;pixels.assign(image.begin(),image.end());clear_debug_runtime();return status();
    }
    if(cmd=="emulation.step") {
        require_rom();
        if(!q.at("frames").is_number_integer()) throw Error("INVALID_ARGUMENT","frames must be an integer");
        auto n=q.at("frames").get<int64_t>();
        if(n<0 || n>36000) throw Error("OUT_OF_RANGE","frames must be 0..36000");
        for(int64_t i=0;i<n;i++) {retro_run();++frame;}
        return {{"frames_executed",n},{"frame",frame}};
    }
    throw Error("UNKNOWN_COMMAND","Unknown command: "+cmd);
}
int main() {
    // Preserve a dedicated protocol descriptor; all legacy core stdout becomes stderr.
    FILE* protocol=_fdopen(_dup(_fileno(stdout)),"wb");
    if(!protocol) return 2;
    _dup2(_fileno(stderr),_fileno(stdout));
    retro_set_environment(environment); retro_set_video_refresh(video);
    retro_set_audio_sample(audio_single);retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll);retro_set_input_state(input);retro_init();
    bool quit=false,oversized=false; std::string line;
    while(!quit && read_request(line,oversized)) {
        json response={{"id",nullptr}};
        try {
            if(oversized) throw Error("REQUEST_TOO_LARGE","Request exceeds 1 MiB");
            auto q=json::parse(line);
            if(!q.is_object()) throw Error("INVALID_REQUEST","Request must be an object");
            if(q.contains("id")) {
                if(!q["id"].is_string() && !q["id"].is_number_integer() && !q["id"].is_null()) throw Error("INVALID_REQUEST","id must be integer, string or null");
                response["id"]=q["id"];
            }
            response["result"]=execute(q,quit);response["ok"]=true;
        } catch(const Error& e) {response["ok"]=false;response["error"]={{"code",e.code},{"message",e.what()}};}
        catch(const json::exception& e) {response["ok"]=false;response["error"]={{"code","INVALID_REQUEST"},{"message",e.what()}};}
        catch(const std::exception& e) {response["ok"]=false;response["error"]={{"code","INTERNAL_ERROR"},{"message",e.what()}};}
        auto text=response.dump(); fprintf(protocol,"%s\n",text.c_str());fflush(protocol);
    }
    if(loaded) retro_unload_game();retro_deinit();fclose(protocol);return 0;
}
