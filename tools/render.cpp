// A tiny offline host for listening tests and screenshots (not shipped).
//   render <plugin.clap> <out.wav> <seconds> [--tempo T] [--preset key] [--param id=value]...
//          [--note key@start+len[:vel]]... [--seq key,key,...@step+gate] [--screen out.ppm] [--touch x,y,x2,y2]
#include <clap/clap.h>
#include <sixteen/screen.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <vector>

struct Ev
{
    uint32_t frame;
    int kind; // 0 on, 1 off, 2 param
    int key;
    double v;
    int id;
};

#include <clap/ext/remote-controls.h>
static void rcChanged(const clap_host_t*) {}
static void rcSuggest(const clap_host_t*, clap_id page) { fprintf(stderr, "suggest_page %u\n", page); }
static const clap_host_remote_controls_t kRc = {rcChanged, rcSuggest};
static const void* hostExt(const clap_host_t*, const char* id)
{
    return strcmp(id, CLAP_EXT_REMOTE_CONTROLS) ? nullptr : &kRc;
}
static void hostNop(const clap_host_t*) {}

struct In
{
    std::vector<clap_event_note_t> notes;
    std::vector<clap_event_param_value_t> params;
    std::vector<const clap_event_header_t*> order;
};
static uint32_t inSize(const clap_input_events_t* l) { return (uint32_t)((In*)l->ctx)->order.size(); }
static const clap_event_header_t* inGet(const clap_input_events_t* l, uint32_t i) { return ((In*)l->ctx)->order[i]; }
static bool outPush(const clap_output_events_t*, const clap_event_header_t*) { return true; }

int main(int argc, char** argv)
{
    if (argc < 4)
        return 2;
    const char* path = argv[1];
    const char* wav = argv[2];
    const double seconds = atof(argv[3]);
    const double sr = 44100;
    double tempo = 120;
    std::string preset, screenOut;
    std::vector<Ev> evs;
    std::vector<int> touch;
    std::vector<std::string> actions;
    for (int i = 4; i < argc; ++i)
    {
        std::string a = argv[i];
        std::string v = i + 1 < argc ? argv[i + 1] : "";
        if (a == "--tempo")
            tempo = atof(v.c_str()), ++i;
        else if (a == "--preset")
            preset = v, ++i;
        else if (a == "--screen")
            screenOut = v, ++i;
        else if (a == "--tap" || a == "--turn" || a == "--push")
        {
            actions.push_back(a + " " + (a == "--push" ? std::string() : v));
            if (a != "--push")
                ++i;
        }
        else if (a == "--touch")
        {
            int x, y, x2, y2;
            sscanf(v.c_str(), "%d,%d,%d,%d", &x, &y, &x2, &y2);
            touch = {x, y, x2, y2};
            ++i;
        }
        else if (a == "--param")
        {
            int id;
            double val;
            double at = 0;
            if (sscanf(v.c_str(), "%d=%lf@%lf", &id, &val, &at) < 2)
                return 3;
            evs.push_back({(uint32_t)(at * sr), 2, 0, val, id});
            ++i;
        }
        else if (a == "--note")
        {
            int key;
            double st, len, vel = 0.8;
            sscanf(v.c_str(), "%d@%lf+%lf:%lf", &key, &st, &len, &vel);
            evs.push_back({(uint32_t)(st * sr), 0, key, vel, 0});
            evs.push_back({(uint32_t)((st + len) * sr), 1, key, 0, 0});
            ++i;
        }
        else if (a == "--seq")
        {
            // keys separated by commas, then @step+gate in seconds; repeats until the end
            std::string keys = v.substr(0, v.find('@'));
            double step, gate;
            sscanf(v.c_str() + v.find('@'), "@%lf+%lf", &step, &gate);
            std::vector<int> k;
            for (char* t = strtok(&keys[0], ","); t; t = strtok(nullptr, ","))
                k.push_back(atoi(t));
            int n = 0;
            for (double t = 0; t + step <= seconds - 1.0; t += step, ++n)
            {
                if (k[n % k.size()] < 0)
                    continue;
                evs.push_back({(uint32_t)(t * sr), 0, k[n % k.size()], (n % 4 == 0) ? 1.0 : 0.7, 0});
                evs.push_back({(uint32_t)((t + gate) * sr), 1, k[n % k.size()], 0, 0});
            }
            ++i;
        }
    }

    void* lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (! lib)
    {
        fprintf(stderr, "%s\n", dlerror());
        return 1;
    }
    auto* entry = (const clap_plugin_entry_t*)dlsym(lib, "clap_entry");
    entry->init(path);
    auto* fac = (const clap_plugin_factory_t*)entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    clap_host_t host{CLAP_VERSION_INIT, nullptr, "render", "", "", "1", hostExt, hostNop, hostNop, hostNop};
    const clap_plugin_t* p = fac->create_plugin(fac, &host, fac->get_plugin_descriptor(fac, 0)->id);
    p->init(p);
    if (! preset.empty())
    {
        auto* pl = (const clap_plugin_preset_load_t*)p->get_extension(p, CLAP_EXT_PRESET_LOAD);
        if (! pl || ! pl->from_location(p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, preset.c_str()))
            fprintf(stderr, "preset %s failed\n", preset.c_str());
    }
    p->activate(p, sr, 1, 64);
    p->start_processing(p);

    std::sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.frame < b.frame || (a.frame == b.frame && a.kind > b.kind); });
    const uint32_t total = (uint32_t)(seconds * sr);
    std::vector<float> L(total), R(total);
    float bufL[64], bufR[64];
    float* chans[2] = {bufL, bufR};
    clap_audio_buffer_t outBuf{};
    outBuf.data32 = chans;
    outBuf.channel_count = 2;
    clap_event_transport_t tr{};
    tr.header = {sizeof tr, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0};
    tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_IS_PLAYING;
    tr.tempo = tempo;
    size_t next = 0;
    int noteId = 0;
    for (uint32_t pos = 0; pos < total; pos += 64)
    {
        const uint32_t n = std::min<uint32_t>(64, total - pos);
        In in;
        in.notes.reserve(64);
        in.params.reserve(64);
        while (next < evs.size() && evs[next].frame < pos + n)
        {
            const Ev& e = evs[next++];
            const uint32_t t = e.frame - pos;
            if (e.kind == 2)
            {
                clap_event_param_value_t pv{};
                pv.header = {sizeof pv, t, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
                pv.param_id = e.id;
                pv.value = e.v;
                pv.note_id = -1, pv.port_index = -1, pv.channel = -1, pv.key = -1;
                in.params.push_back(pv);
                in.order.push_back(&in.params.back().header);
            }
            else
            {
                clap_event_note_t ne{};
                ne.header = {sizeof ne, t, CLAP_CORE_EVENT_SPACE_ID,
                             (uint16_t)(e.kind == 0 ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0};
                ne.note_id = e.kind == 0 ? noteId++ : -1;
                ne.port_index = 0;
                ne.channel = 0;
                ne.key = (int16_t)e.key;
                ne.velocity = e.v;
                in.notes.push_back(ne);
                in.order.push_back(&in.notes.back().header);
            }
        }
        clap_input_events_t ie{&in, inSize, inGet};
        clap_output_events_t oe{nullptr, outPush};
        clap_process_t proc{};
        proc.steady_time = pos;
        proc.frames_count = n;
        proc.transport = &tr;
        proc.audio_outputs = &outBuf;
        proc.audio_outputs_count = 1;
        proc.in_events = &ie;
        proc.out_events = &oe;
        p->process(p, &proc);
        for (uint32_t i = 0; i < n; ++i)
            L[pos + i] = bufL[i], R[pos + i] = bufR[i];
    }

    if (! screenOut.empty())
    {
        auto* scr = (const sixteen_plugin_screen_t*)p->get_extension(p, SIXTEEN_EXT_SCREEN);
        const int W = 780, H = getenv("RENDER_H") ? atoi(getenv("RENDER_H")) : 285;
        std::vector<uint32_t> px(W * H, 0xFFFF00FF);
        scr->on_open(p, W, H);
        sixteen_screen_surface_t s{sizeof(sixteen_screen_surface_t), SIXTEEN_SCREEN_VERSION, px.data(), W, H, W, 0, 0};
        sixteen_screen_rect_t d[16];
        scr->render(p, &s, true, d, 16);
        for (const std::string& act : actions)
        {
            int x = 0, y = 0;
            if (act.rfind("--tap", 0) == 0 && sscanf(act.c_str() + 6, "%d,%d", &x, &y) == 2)
            {
                scr->touch(p, SIXTEEN_TOUCH_DOWN, x, y);
                scr->touch(p, SIXTEEN_TOUCH_UP, x, y);
            }
            else if (act.rfind("--turn", 0) == 0)
                scr->selector_turn(p, atoi(act.c_str() + 7));
            else if (act == "--push ")
                scr->selector_push(p);
            fprintf(stderr, "%s\n", act.c_str());
        }
        if (! actions.empty())
        {
            p->on_main_thread(p);
            clap_input_events_t ie{nullptr, [](const clap_input_events_t*) -> uint32_t { return 0; }, nullptr};
            clap_output_events_t oe{nullptr, outPush};
            clap_process_t proc{};
            proc.frames_count = 64;
            proc.audio_outputs = &outBuf;
            proc.audio_outputs_count = 1;
            proc.in_events = &ie;
            proc.out_events = &oe;
            p->process(p, &proc);
            scr->render(p, &s, false, d, 16);
        }
        if (! touch.empty())
        {
            scr->touch(p, SIXTEEN_TOUCH_DOWN, touch[0], touch[1]);
            scr->touch(p, SIXTEEN_TOUCH_MOVE, touch[2], touch[3]);
            scr->touch(p, SIXTEEN_TOUCH_UP, touch[2], touch[3]);
            p->on_main_thread(p);
            // let the audio side pick up the screen's edits
            clap_input_events_t ie{nullptr, [](const clap_input_events_t*) -> uint32_t { return 0; }, nullptr};
            clap_output_events_t oe{nullptr, outPush};
            clap_process_t proc{};
            proc.frames_count = 64;
            proc.audio_outputs = &outBuf;
            proc.audio_outputs_count = 1;
            proc.in_events = &ie;
            proc.out_events = &oe;
            p->process(p, &proc);
            const uint32_t k = scr->render(p, &s, false, d, 16);
            fprintf(stderr, "touch repainted %u rect(s)\n", k);
        }
        {
            // The partial repaints must leave exactly what a full repaint draws.
            std::vector<uint32_t> full(W * H, 0xFFFF00FF);
            sixteen_screen_surface_t fs{sizeof(sixteen_screen_surface_t), SIXTEEN_SCREEN_VERSION, full.data(), W, H, W, 0, 0};
            scr->render(p, &fs, true, d, 16);
            size_t diff = 0;
            for (size_t i = 0; i < full.size(); ++i)
                diff += full[i] != px[i];
            fprintf(stderr, "partial vs full: %zu pixel(s) differ\n", diff);
        }
        FILE* f = fopen(screenOut.c_str(), "wb");
        fprintf(f, "P6\n%d %d\n255\n", W, H);
        for (uint32_t v : px)
        {
            unsigned char rgb[3] = {(unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v};
            fwrite(rgb, 1, 3, f);
        }
        fclose(f);
        scr->on_close(p);
    }

    p->stop_processing(p);
    p->deactivate(p);
    p->destroy(p);
    entry->deinit();

    // 16-bit stereo WAV
    FILE* f = fopen(wav, "wb");
    auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f), u32(36 + total * 4), fwrite("WAVEfmt ", 1, 8, f), u32(16), u16(1), u16(2), u32(44100),
        u32(44100 * 4), u16(4), u16(16), fwrite("data", 1, 4, f), u32(total * 4);
    float peak = 0;
    for (uint32_t i = 0; i < total; ++i)
    {
        peak = std::max(peak, std::fabs(L[i]));
        int16_t a = (int16_t)std::lround(std::max(-1.f, std::min(1.f, L[i])) * 32767);
        int16_t b = (int16_t)std::lround(std::max(-1.f, std::min(1.f, R[i])) * 32767);
        fwrite(&a, 2, 1, f), fwrite(&b, 2, 1, f);
    }
    fclose(f);
    fprintf(stderr, "peak %.3f\n", peak);
    return 0;
}
