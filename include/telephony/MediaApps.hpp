#ifndef __SIPGW_MEDIA_APPS_HPP
#define __SIPGW_MEDIA_APPS_HPP

#include <string>
#include <map>
#include <vector>
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <ctime>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <boost/bind.hpp>
#include <boost/function.hpp>
#include <nitro/IOService.hpp>
#include <nitro/Timer.hpp>
#include <nitro/Timing.hpp>
#include <util/SharedBuffer.hpp>
#include <cstdint>
#include <iostream>
#include <telephony/WavWriter.hpp>
#include <telephony/G711Codec.hpp>
#include <telephony/G722Codec.hpp>
#include <telephony/Transcoder.hpp>
#include <telephony/PgDatabase.hpp>
#include <telephony/SIPAgent.hpp>

namespace sipgw {

using namespace nitro;
using namespace util;

struct MediaDtmfEdge {
    unsigned event;
    bool fired;
    MediaDtmfEdge() : event(255), fired(false) {}
};

class MediaApps {
public:
    typedef boost::function<void(const std::string &call_id, const std::string &action,
                                 const std::string &target)> BotDoneHandler;
    typedef boost::function<void(const std::string &mailbox)> MwiHandler;
    typedef boost::function<void(const std::string &mailbox, const std::string &path,
                                 bool added)> VmFileHandler;

    MediaApps() : db_(NULL), agent_(NULL), seq_(1), ts_(0), ssrc_(0x51707701) {}

    void init(const IOService::Pointer &io, SIPAgent *agent, PgDatabase *db,
              const std::string &record_dir, const std::string &media_dir) {
        io_ = io; agent_ = agent; db_ = db;
        record_dir_ = record_dir; media_dir_ = media_dir;
        mkdir_p(record_dir_); mkdir_p(media_dir_);
        tick_ = new Timer(io_);
        arm_tick();
    }

    void start_recording(const std::string &call_id, int tenant_id,
                         const std::string &from, const std::string &to) {
        Rec &r = recs_[call_id];
        r.tenant_id = tenant_id; r.from = from; r.to = to;
        r.path = record_dir_ + "/" + call_id + ".wav";
        r.wav.open(r.path, 8000, 2);
        r.active = true;
    }

    bool is_recording(const std::string &call_id) const {
        std::map<std::string, Rec>::const_iterator i = recs_.find(call_id);
        return i != recs_.end() && i->second.active;
    }

    void on_rtp(const std::string &call_id, int direction,
                const uint8_t *payload, size_t len, uint8_t pt) {
        if (pt == 0 || pt == 8 || pt == 9)
            rtp_pt_[call_id] = pt;
        std::map<std::string, Rec>::iterator it = recs_.find(call_id);
        if (it != recs_.end() && it->second.active && payload && len) {
            int16_t pcm[640];
            int n = Transcoder::payload_to_pcm8k(pt, payload, (int)len, pcm, 640, g722_);
            if (n > 0) {
                if (direction == 0) {
                    it->second.left.assign(pcm, pcm + n);
                    it->second.have_l = true;
                } else {
                    it->second.right.assign(pcm, pcm + n);
                    it->second.have_r = true;
                }
                flush_rec(it->second);
            }
        }
        std::map<std::string, LocalApp>::iterator la = apps_.find(call_id);
        if (la != apps_.end() && la->second.mode == LocalApp::VM_RECORD && payload && len) {
            int16_t pcm[640];
            int n = Transcoder::payload_to_pcm8k(pt, payload, (int)len, pcm, 640, g722_);
            if (n > 0) la->second.wav.write_mono_s16(pcm, n);
        }
        if (la != apps_.end() && la->second.mode == LocalApp::BOT_LISTEN && payload && len) {
            if (pt == 9) {
                int16_t pcm16[640];
                int n = g722_.decode(payload, (int)len, pcm16, 640);
                if (n > 0) {
                    la->second.wav_rate = 16000;
                    la->second.pcm.insert(la->second.pcm.end(), pcm16, pcm16 + n);
                    la->second.listen_samples += n;
                }
            } else {
                int16_t pcm[640];
                int n = Transcoder::payload_to_pcm8k(pt, payload, (int)len, pcm, 640, g722_);
                if (n > 0) {
                    la->second.wav_rate = 8000;
                    la->second.pcm.insert(la->second.pcm.end(), pcm, pcm + n);
                    la->second.listen_samples += n;
                }
            }
        }
        if (la != apps_.end() && (la->second.mode == LocalApp::IVR_COLLECT ||
            la->second.mode == LocalApp::VM_PIN ||
            la->second.mode == LocalApp::VM_PLAY ||
            la->second.mode == LocalApp::FEATURE_COLLECT) &&
            payload && len)
            maybe_dtmf(call_id, la->second, pt, payload, len);
        if (direction == 0 && payload && len)
            conf_capture(call_id, pt, payload, len);
    }

    void stop_recording(const std::string &call_id) {
        std::map<std::string, Rec>::iterator it = recs_.find(call_id);
        if (it == recs_.end()) return;
        it->second.wav.close();
        if (db_ && it->second.active) {
            char sql[4096];
            std::string path = db_->quote(it->second.path);
            std::string from = db_->quote(it->second.from);
            std::string to = db_->quote(it->second.to);
            std::string cid = db_->quote(call_id);
            snprintf(sql, sizeof(sql),
                "INSERT INTO pbx_recording (tenant_id, call_id, caller, callee, audio_path, duration_sec) "
                "VALUES (%d, %s, %s, %s, %s, %d);"
                "INSERT INTO pbx_webhook_event "
                "(event_type, call_id, caller, callee, disposition, recording_path) "
                "VALUES ('recording.ready', %s, %s, %s, 'answered', %s);"
                "UPDATE pbx_cdr SET recording_path = %s WHERE call_id = %s AND recording_path = ''",
                it->second.tenant_id, cid.c_str(), from.c_str(), to.c_str(),
                path.c_str(), it->second.wav.duration_sec(),
                cid.c_str(), from.c_str(), to.c_str(), path.c_str(),
                path.c_str(), cid.c_str());
            db_->exec_async(sql);
        }
        recs_.erase(it);
    }

    bool start_voicemail(const std::string &call_id, int tenant_id,
                         const std::string &mailbox, const std::string &caller,
                         bool answer = true) {
        LocalApp a;
        a.mode = LocalApp::VM_GREET;
        a.tenant_id = tenant_id;
        a.mailbox = mailbox;
        a.caller = caller;
        a.ticks = 0;
        a.play_path = media_dir_ + "/vm-greet-" + safe_id(mailbox) + ".wav";
        a.loop_play = false;
        a.max_ticks = file_ok(a.play_path) ? 750 : 40;
        apps_.erase(call_id);
        apps_[call_id] = a;
        if (file_ok(apps_[call_id].play_path))
            apps_[call_id].play.open(apps_[call_id].play_path);
        if (agent_ && answer) agent_->accept_call(call_id, EndPoint());
        return true;
    }

    bool start_vm_retrieve(const std::string &call_id, int tenant_id,
                           const std::string &mailbox, const std::string &pin,
                           const std::vector<std::string> &paths,
                           const std::vector<long> &ids, bool answer = true) {
        LocalApp a;
        a.mode = LocalApp::VM_PIN;
        a.tenant_id = tenant_id;
        a.mailbox = mailbox;
        a.pin = pin.empty() ? "1234" : pin;
        a.vm_paths = paths;
        a.vm_ids = ids;
        a.vm_idx = 0;
        a.pin_tries = 0;
        a.ticks = 0;
        a.max_ticks = 750;
        a.dtmf_event = 255;
        a.dtmf_fired = false;
        apps_.erase(call_id);
        apps_[call_id] = a;
        if (agent_ && answer) agent_->accept_call(call_id, EndPoint());
        return true;
    }

    bool start_voicebot(const std::string &call_id, int tenant_id,
                        const std::string &bot_name,
                        const std::string &stt_url, const std::string &tts_url,
                        const std::string &from, const std::string &to,
                        bool answer = true) {
        LocalApp a;
        a.mode = LocalApp::BOT_PROMPT;
        a.tenant_id = tenant_id;
        a.bot_name = bot_name;
        a.stt_url = stt_url;
        a.tts_url = tts_url;
        a.caller = from;
        a.called = to;
        a.ticks = 0;
        a.play_path = media_dir_ + "/bot-greet.wav";
        a.loop_play = false;
        a.max_ticks = file_ok(a.play_path) ? 400 : 50;
        apps_.erase(call_id);
        apps_[call_id] = a;
        if (agent_) {
            int npt = agent_->negotiated_pt(call_id);
            if (npt == 0 || npt == 8 || npt == 9)
                rtp_pt_[call_id] = (uint8_t)npt;
        }
        if (file_ok(apps_[call_id].play_path))
            apps_[call_id].play.open(apps_[call_id].play_path);
        if (agent_ && answer) agent_->accept_call(call_id, EndPoint());
        return true;
    }

    bool start_ivr(const std::string &call_id, int tenant_id,
                   const std::string &menu_name, int timeout_seconds,
                   bool answer = true, const std::string &prompt_path = "") {
        LocalApp a;
        a.mode = LocalApp::IVR_COLLECT;
        a.tenant_id = tenant_id;
        a.bot_name = menu_name;
        a.ticks = 0;
        a.max_ticks = timeout_seconds > 0 ? timeout_seconds * 50 : 500;
        a.dtmf_event = 255;
        a.dtmf_fired = false;
        a.play_path = prompt_path;
        a.loop_play = true;
        apps_.erase(call_id);
        apps_[call_id] = a;
        if (file_ok(prompt_path))
            apps_[call_id].play.open(prompt_path);
        if (agent_ && answer) agent_->accept_call(call_id, EndPoint());
        return true;
    }

    bool start_feature(const std::string &call_id, const std::string &ext,
                       const std::string &action, const std::string &dest,
                       bool answer = true) {
        LocalApp a;
        a.caller = ext;
        a.bot_name = action;
        a.called = dest;
        a.ticks = 0;
        a.dtmf_event = 255;
        a.dtmf_fired = false;
        if (dest.empty() && (action == "cfu" || action == "cfb" || action == "cfna")) {
            a.mode = LocalApp::FEATURE_COLLECT;
            a.max_ticks = 400;
        } else {
            a.mode = LocalApp::FEATURE_TONE;
            a.max_ticks = 40;
        }
        apps_.erase(call_id);
        apps_[call_id] = a;
        if (agent_ && answer) agent_->accept_call(call_id, EndPoint());
        return true;
    }

    void stop_app(const std::string &call_id) { apps_.erase(call_id); }

    bool has_app(const std::string &call_id) const {
        return apps_.find(call_id) != apps_.end();
    }

    // Mix up to CONF_MAX legs of PCM. Hairpin must be disabled by the caller
    // (set_rtp_relay to a zero port) so this inject is the only audio path.
    static const int CONF_MAX = 3;

    bool start_conference(const std::vector<std::string> &legs) {
        if (legs.size() < 2 || legs.size() > (size_t)CONF_MAX) return false;
        for (size_t i = 0; i < legs.size(); ++i)
            stop_conference(legs[i]);
        ConfRoom room;
        room.id = seq_++;
        for (size_t i = 0; i < legs.size(); ++i) {
            ConfLeg L;
            L.call_id = legs[i];
            L.pt = 8;
            L.seq = 1;
            L.ts = 0;
            L.ssrc = 0x434F4E00u + (uint32_t)i;
            L.have = false;
            room.legs.push_back(L);
            conf_index_[legs[i]] = room.id;
            if (agent_) agent_->set_rtp_relay(legs[i], EndPoint());
        }
        confs_[room.id] = room;
        std::cout << "\n[CONF] mix " << room.legs.size() << " legs"
                  << std::flush;
        return true;
    }

    void stop_conference(const std::string &call_id) {
        std::map<std::string, uint32_t>::iterator ix = conf_index_.find(call_id);
        if (ix == conf_index_.end()) return;
        uint32_t id = ix->second;
        std::map<uint32_t, ConfRoom>::iterator it = confs_.find(id);
        if (it != confs_.end()) {
            for (size_t i = 0; i < it->second.legs.size(); ++i)
                conf_index_.erase(it->second.legs[i].call_id);
            confs_.erase(it);
        } else {
            conf_index_.erase(ix);
        }
    }

    bool in_conference(const std::string &call_id) const {
        return conf_index_.find(call_id) != conf_index_.end();
    }

    bool start_moh(const std::string &call_id, int timeout_seconds,
                   bool answer = true) {
        LocalApp a;
        a.mode = LocalApp::MOH;
        a.ticks = 0;
        a.max_ticks = timeout_seconds > 0 ? timeout_seconds * 50 : 3000;
        apps_[call_id] = a;
        if (agent_ && answer) agent_->accept_call(call_id, EndPoint());
        return true;
    }

    // Returns true once per RFC 2833 key-up. Shared by IVR and in-call *2.
    bool dtmf_digit(const std::string &call_id, uint8_t pt,
                   const uint8_t *payload, size_t len, char &out) {
        out = 0;
        if (!payload || pt == 0 || pt == 8 || pt == 9) return false;
        if (len < 4 || len > 16) return false;
        unsigned event = payload[0] & 0x7f;
        bool end = (payload[1] & 0x80) != 0;
        static const char map[] = "0123456789*#ABCD";
        if (event > 15) return false;
        MediaDtmfEdge &s = dtmf_[call_id];
        if (event != s.event) { s.event = event; s.fired = false; }
        if (!end || s.fired) return false;
        s.fired = true;
        out = map[event];
        return true;
    }

    void on_call_ended(const std::string &call_id) {
        finish_vm_if_needed(call_id, true);
        stop_recording(call_id);
        stop_conference(call_id);
        apps_.erase(call_id);
        dtmf_.erase(call_id);
        rtp_pt_.erase(call_id);
    }

    void set_bot_done_handler(const BotDoneHandler &h) { bot_done_ = h; }
    void set_mwi_handler(const MwiHandler &h) { mwi_ = h; }
    void set_vm_file_handler(const VmFileHandler &h) { vm_file_ = h; }

    bool in_collect_app(const std::string &call_id) const {
        std::map<std::string, LocalApp>::const_iterator i = apps_.find(call_id);
        if (i == apps_.end()) return false;
        return i->second.mode == LocalApp::IVR_COLLECT ||
               i->second.mode == LocalApp::VM_PIN ||
               i->second.mode == LocalApp::VM_PLAY ||
               i->second.mode == LocalApp::FEATURE_COLLECT;
    }

    void inject_digit(const std::string &call_id, char digit) {
        std::map<std::string, LocalApp>::iterator i = apps_.find(call_id);
        if (i == apps_.end()) return;
        apply_digit(call_id, i->second, digit);
    }

private:
    struct Rec {
        WavWriter wav;
        int tenant_id;
        std::string from, to, path;
        std::vector<int16_t> left, right;
        bool have_l, have_r, active;
        Rec() : tenant_id(0), have_l(false), have_r(false), active(false) {}
    };
    struct LocalApp {
        enum Mode { NONE, VM_GREET, VM_RECORD, VM_PIN, VM_PLAY,
                    BOT_PROMPT, BOT_LISTEN, BOT_WAIT, BOT_SPEAK,
                    IVR_COLLECT, MOH, FEATURE_TONE, FEATURE_COLLECT };
        Mode mode;
        int tenant_id, ticks, max_ticks, listen_samples;
        unsigned dtmf_event;
        bool dtmf_fired, loop_play;
        std::string mailbox, caller, called, bot_name, stt_url, tts_url, path;
        std::string play_path, reply_path, pin, pin_buf;
        std::vector<std::string> vm_paths;
        std::vector<long> vm_ids;
        int vm_idx, pin_tries, last_digit_tick, wav_rate;
        WavWriter wav;
        WavPlay play;
        std::vector<int16_t> pcm;
        LocalApp() : mode(NONE), tenant_id(0), ticks(0), max_ticks(0),
                     listen_samples(0), dtmf_event(255), dtmf_fired(false),
                     loop_play(false), vm_idx(0), pin_tries(0), last_digit_tick(-50),
                     wav_rate(8000) {}
    };
    struct ConfLeg {
        std::string call_id;
        std::vector<int16_t> pcm;
        uint8_t pt;
        uint16_t seq;
        uint32_t ts, ssrc;
        bool have;
        ConfLeg() : pt(8), seq(1), ts(0), ssrc(0), have(false) {}
    };
    struct ConfRoom {
        uint32_t id;
        std::vector<ConfLeg> legs;
        ConfRoom() : id(0) {}
    };

    static bool file_ok(const std::string &p) {
        if (p.empty()) return false;
        struct stat st;
        return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size >= 44;
    }

    static std::string safe_id(const std::string &s) {
        std::string o;
        for (size_t i = 0; i < s.size() && o.size() < 120; ++i) {
            char c = s[i];
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '-')
                o.push_back(c);
            else
                o.push_back('_');
        }
        return o.empty() ? std::string("x") : o;
    }

    static void mkdir_p(const std::string &d) {
        if (d.empty()) return;
        size_t slash = d.find_last_of('/');
        if (slash != std::string::npos && slash > 0)
            mkdir(d.substr(0, slash).c_str(), 0755);
        mkdir(d.c_str(), 0755);
    }

    void flush_rec(Rec &r) {
        if (!(r.have_l || r.have_r)) return;
        int n = (int)std::max(r.left.size(), r.right.size());
        if (!n) return;
        r.left.resize((size_t)n, 0);
        r.right.resize((size_t)n, 0);
        r.wav.write_stereo_s16(&r.left[0], &r.right[0], n);
        r.left.clear(); r.right.clear();
        r.have_l = r.have_r = false;
    }

    void arm_tick() {
        tick_->expires_from_now(Timing::milliseconds(20));
        tick_->wait(boost::bind(&MediaApps::on_tick, this));
    }

    void on_tick() {
        std::vector<std::string> ids;
        for (std::map<std::string, LocalApp>::iterator i = apps_.begin();
             i != apps_.end(); ++i)
            ids.push_back(i->first);
        for (size_t k = 0; k < ids.size(); ++k) {
            std::map<std::string, LocalApp>::iterator it = apps_.find(ids[k]);
            if (it == apps_.end()) continue;
            step_app(ids[k], it->second);
        }
        mix_conferences();
        arm_tick();
    }

    void step_app(const std::string &call_id, LocalApp &a) {
        a.ticks++;
        if (a.mode == LocalApp::VM_GREET || a.mode == LocalApp::BOT_PROMPT ||
            a.mode == LocalApp::BOT_SPEAK || a.mode == LocalApp::IVR_COLLECT ||
            a.mode == LocalApp::MOH || a.mode == LocalApp::VM_PIN ||
            a.mode == LocalApp::VM_PLAY || a.mode == LocalApp::FEATURE_TONE ||
            a.mode == LocalApp::FEATURE_COLLECT) {
            double f = 440.0;
            if (a.mode == LocalApp::IVR_COLLECT) f = 350.0;
            else if (a.mode == LocalApp::MOH) f = 425.0;
            else if (a.mode == LocalApp::BOT_SPEAK) f = 660.0;
            else if (a.mode == LocalApp::VM_PIN) f = 480.0;
            else if (a.mode == LocalApp::FEATURE_TONE) f = 880.0;
            else if (a.mode == LocalApp::FEATURE_COLLECT) f = 520.0;
            if (a.mode == LocalApp::VM_PLAY) {
                if (!play_wav_frame(call_id, a) && a.play.eof() && a.ticks > 5) {
                    if (!vm_next(call_id, a, false)) return;
                }
            } else if (!play_wav_frame(call_id, a))
                play_tone_frame(call_id, f);
        }
        if (a.mode == LocalApp::VM_GREET &&
            (a.ticks >= a.max_ticks ||
             (a.play.is_open() && a.play.eof() && a.ticks > 5))) {
            a.mode = LocalApp::VM_RECORD;
            a.ticks = 0;
            a.max_ticks = 1500; // 30s
            a.play.close();
            a.path = media_dir_ + "/vm-" + a.mailbox + "-" + call_id + ".wav";
            a.wav.open(a.path, 8000, 1);
        } else if (a.mode == LocalApp::VM_RECORD && a.ticks >= a.max_ticks) {
            finish_vm_if_needed(call_id, false);
            if (agent_) agent_->end_call(call_id);
            apps_.erase(call_id);
        } else if (a.mode == LocalApp::BOT_PROMPT &&
                   (a.ticks >= a.max_ticks ||
                    (a.play.is_open() && a.play.eof() && a.ticks > 5))) {
            a.mode = LocalApp::BOT_LISTEN;
            a.ticks = 0;
            a.max_ticks = 250; // 5s listen
            a.pcm.clear();
            a.play.close();
        } else if (a.mode == LocalApp::BOT_LISTEN && a.ticks >= a.max_ticks) {
            queue_bot_turn(call_id, a);
            a.mode = LocalApp::BOT_WAIT;
            a.ticks = 0;
            a.max_ticks = 500; // 10s for worker STT/LLM/TTS
        } else if (a.mode == LocalApp::BOT_WAIT) {
            if (file_ok(a.reply_path)) {
                a.play.close();
                a.play.open(a.reply_path);
                a.mode = LocalApp::BOT_SPEAK;
                a.ticks = 0;
                a.max_ticks = 750;
                a.loop_play = false;
            } else if (a.ticks >= a.max_ticks) {
                if (agent_) agent_->end_call(call_id);
                apps_.erase(call_id);
            }
        } else if (a.mode == LocalApp::BOT_SPEAK &&
                   (a.ticks >= a.max_ticks ||
                    (a.play.is_open() && a.play.eof() && a.ticks > 5))) {
            if (agent_) agent_->end_call(call_id);
            apps_.erase(call_id);
        } else if (a.mode == LocalApp::VM_PIN && a.ticks >= a.max_ticks) {
            if (agent_) agent_->end_call(call_id);
            apps_.erase(call_id);
        } else if (a.mode == LocalApp::VM_PLAY && a.ticks >= a.max_ticks) {
            vm_next(call_id, a, false);
            return;
        } else if (a.mode == LocalApp::IVR_COLLECT && a.ticks >= a.max_ticks) {
            std::string cid = call_id;
            apps_.erase(call_id);
            if (bot_done_) bot_done_(cid, "timeout", "");
        } else if (a.mode == LocalApp::MOH && a.ticks >= a.max_ticks) {
            std::string cid = call_id;
            apps_.erase(call_id);
            if (bot_done_) bot_done_(cid, "queue_overflow", "");
        } else if (a.mode == LocalApp::FEATURE_TONE && a.ticks >= a.max_ticks) {
            if (agent_) agent_->end_call(call_id);
            apps_.erase(call_id);
        } else if (a.mode == LocalApp::FEATURE_COLLECT && a.ticks >= a.max_ticks) {
            if (agent_) agent_->end_call(call_id);
            apps_.erase(call_id);
        }
    }

    void vm_begin_play(LocalApp &a) {
        a.play.close();
        a.loop_play = false;
        while (a.vm_idx < (int)a.vm_paths.size()) {
            if (file_ok(a.vm_paths[(size_t)a.vm_idx]) &&
                a.play.open(a.vm_paths[(size_t)a.vm_idx])) {
                a.mode = LocalApp::VM_PLAY;
                a.ticks = 0;
                a.max_ticks = 1500;
                return;
            }
            a.vm_idx++;
        }
        a.mode = LocalApp::NONE;
    }

    bool vm_next(const std::string &call_id, LocalApp &a, bool delete_cur) {
        std::string cur_path;
        if (a.vm_idx < (int)a.vm_paths.size())
            cur_path = a.vm_paths[(size_t)a.vm_idx];
        if (delete_cur && db_) {
            if (a.vm_idx < (int)a.vm_ids.size() && a.vm_ids[(size_t)a.vm_idx] > 0) {
                char sql[256];
                snprintf(sql, sizeof(sql),
                    "UPDATE pbx_voicemail_message SET is_new=FALSE WHERE message_id=%ld;"
                    "DELETE FROM pbx_voicemail_message WHERE message_id=%ld",
                    a.vm_ids[(size_t)a.vm_idx], a.vm_ids[(size_t)a.vm_idx]);
                db_->exec_async(sql);
            } else if (!cur_path.empty()) {
                std::string path = db_->quote(cur_path);
                char sql[512];
                snprintf(sql, sizeof(sql),
                    "DELETE FROM pbx_voicemail_message WHERE audio_path=%s",
                    path.c_str());
                db_->exec_async(sql);
            }
            if (vm_file_ && !cur_path.empty())
                vm_file_(a.mailbox, cur_path, false);
        } else if (db_ && a.vm_idx < (int)a.vm_ids.size() &&
                   a.vm_ids[(size_t)a.vm_idx] > 0) {
            char sql[160];
            snprintf(sql, sizeof(sql),
                "UPDATE pbx_voicemail_message SET is_new=FALSE WHERE message_id=%ld",
                a.vm_ids[(size_t)a.vm_idx]);
            db_->exec_async(sql);
        }
        a.vm_idx++;
        vm_begin_play(a);
        if (a.mode == LocalApp::NONE) {
            if (mwi_) mwi_(a.mailbox);
            if (agent_) agent_->end_call(call_id);
            apps_.erase(call_id);
            return false;
        }
        return true;
    }

    bool play_wav_frame(const std::string &call_id, LocalApp &a) {
        if (!a.play.is_open()) return false;
        int src_rate = a.play.rate() > 0 ? a.play.rate() : 8000;
        uint8_t pt = session_pt(call_id);
        int want = 160;
        if (src_rate >= 16000)
            want = 320;
        else if (pt == 9)
            want = 160;
        int16_t pcm[640];
        int n = a.play.read_mono_s16(pcm, want);
        if (n <= 0) {
            if (a.loop_play && !a.play_path.empty()) {
                a.play.rewind_data();
                n = a.play.read_mono_s16(pcm, want);
            }
            if (n <= 0) return false;
        }
        inject_pcm_frame(call_id, pcm, n, src_rate);
        return true;
    }

    void queue_bot_turn(const std::string &call_id, LocalApp &a) {
        std::string sid = safe_id(call_id);
        a.path = media_dir_ + "/bot-" + sid + "-in.wav";
        a.reply_path = media_dir_ + "/bot-" + sid + "-out.wav";
        unlink(a.reply_path.c_str());
        WavWriter w;
        int rate = a.wav_rate > 0 ? a.wav_rate : 8000;
        if (w.open(a.path, rate, 1) && !a.pcm.empty())
            w.write_mono_s16(&a.pcm[0], (int)a.pcm.size());
        w.close();
        if (!db_) return;
        std::string cid = db_->quote(call_id);
        std::string in = db_->quote(a.path);
        std::string out = db_->quote(a.reply_path);
        char sql[2048];
        snprintf(sql, sizeof(sql),
            "INSERT INTO pbx_bot_turn (call_id, audio_path, reply_path, status) "
            "VALUES (%s, %s, %s, 'queued')",
            cid.c_str(), in.c_str(), out.c_str());
        db_->exec_async(sql);
    }

    uint8_t session_pt(const std::string &call_id) {
        std::map<std::string, uint8_t>::iterator ip = rtp_pt_.find(call_id);
        if (ip != rtp_pt_.end()) return ip->second;
        if (agent_) {
            int npt = agent_->negotiated_pt(call_id);
            if (npt == 0 || npt == 8 || npt == 9) {
                rtp_pt_[call_id] = (uint8_t)npt;
                return (uint8_t)npt;
            }
        }
        return 8;
    }

    void inject_alaw_pcm(const std::string &call_id, const int16_t *pcm, int n) {
        inject_pcm_frame(call_id, pcm, n, 8000);
    }

    void inject_pcm_frame(const std::string &call_id, const int16_t *pcm, int n, int src_rate) {
        if (!agent_ || !pcm || n <= 0) return;
        uint8_t pt = session_pt(call_id);
        uint8_t payload[320];
        int pn = 0;
        uint32_t ts_inc = 160;
        if (pt == 9) {
            int16_t pcm16[640];
            const int16_t *enc = pcm;
            int ns = n;
            if (src_rate >= 16000) {
                if (ns > 320) ns = 320;
                if (ns & 1) ns -= 1;
                enc = pcm;
            } else {
                if (n > 160) n = 160;
                telephony::G722Codec::upsample_8k_to_16k(pcm, n, pcm16);
                enc = pcm16;
                ns = n * 2;
            }
            if (ns < 2) return;
            pn = g722_.encode(enc, ns, payload, 320);
            ts_inc = (uint32_t)(ns / 2); // RFC 3551: G.722 RTP clock is 8 kHz
        } else if (pt == 0) {
            int16_t pcm8[160];
            const int16_t *src = pcm;
            int n8 = n;
            if (src_rate >= 16000) {
                telephony::G722Codec::downsample_16k_to_8k(pcm, n, pcm8);
                n8 = n / 2;
                src = pcm8;
            }
            if (n8 > 160) n8 = 160;
            for (int i = 0; i < n8; ++i)
                payload[i] = telephony::G711Codec::linear_to_ulaw(src[i]);
            pn = n8;
            ts_inc = (uint32_t)n8;
        } else {
            int16_t pcm8[160];
            const int16_t *src = pcm;
            int n8 = n;
            if (src_rate >= 16000) {
                telephony::G722Codec::downsample_16k_to_8k(pcm, n, pcm8);
                n8 = n / 2;
                src = pcm8;
            }
            if (n8 > 160) n8 = 160;
            for (int i = 0; i < n8; ++i)
                payload[i] = telephony::G711Codec::linear_to_alaw(src[i]);
            pn = n8;
            pt = 8;
            ts_inc = (uint32_t)n8;
        }
        if (pn <= 0) return;
        SharedBuffer::Pointer buf = new SharedBuffer(12 + (size_t)pn);
        uint8_t *p = buf->bytes().begin();
        p[0] = 0x80; p[1] = pt;
        uint16_t seq = htons_u16(seq_++);
        memcpy(p + 2, &seq, 2);
        uint32_t ts = hton_u32(ts_); ts_ += ts_inc;
        memcpy(p + 4, &ts, 4);
        uint32_t ssrc = hton_u32(ssrc_);
        memcpy(p + 8, &ssrc, 4);
        memcpy(p + 12, payload, (size_t)pn);
        agent_->inject_peer_rtp(call_id, buf, 12 + (size_t)pn);
    }

    void play_tone_frame(const std::string &call_id, double freq) {
        if (!agent_) return;
        const int n = 160;
        int16_t pcm[160];
        static int tone_i = 0;
        for (int i = 0; i < n; ++i) {
            double t = (tone_i + i) / 8000.0;
            pcm[i] = (int16_t)(8000.0 * sin(2.0 * 3.14159265 * freq * t));
        }
        tone_i += n;
        inject_alaw_pcm(call_id, pcm, n);
    }

    void conf_capture(const std::string &call_id, uint8_t pt,
                      const uint8_t *payload, size_t len) {
        std::map<std::string, uint32_t>::iterator ix = conf_index_.find(call_id);
        if (ix == conf_index_.end()) return;
        if (pt != 0 && pt != 8) return;
        std::map<uint32_t, ConfRoom>::iterator it = confs_.find(ix->second);
        if (it == confs_.end()) return;
        for (size_t i = 0; i < it->second.legs.size(); ++i) {
            ConfLeg &L = it->second.legs[i];
            if (L.call_id != call_id) continue;
            int16_t pcm[640];
            int n = Transcoder::payload_to_pcm8k(pt, payload, (int)len, pcm, 640, g722_);
            if (n <= 0) return;
            L.pcm.assign(pcm, pcm + n);
            L.pt = pt;
            L.have = true;
            return;
        }
    }

    static int16_t clip16(int v) {
        if (v > 32767) return 32767;
        if (v < -32768) return (int16_t)-32768;
        return (int16_t)v;
    }

    void mix_conferences() {
        if (!agent_ || confs_.empty()) return;
        std::map<uint32_t, ConfRoom>::iterator it;
        for (it = confs_.begin(); it != confs_.end(); ++it) {
            ConfRoom &room = it->second;
            size_t nlegs = room.legs.size();
            if (nlegs < 2) continue;
            for (size_t d = 0; d < nlegs; ++d) {
                int n = 160;
                for (size_t s = 0; s < nlegs; ++s) {
                    if (s == d || !room.legs[s].have) continue;
                    if ((int)room.legs[s].pcm.size() > n)
                        n = (int)room.legs[s].pcm.size();
                }
                if (n > 640) n = 640;
                int16_t mix[640];
                for (int i = 0; i < n; ++i) mix[i] = 0;
                bool any = false;
                for (size_t s = 0; s < nlegs; ++s) {
                    if (s == d || !room.legs[s].have) continue;
                    any = true;
                    const std::vector<int16_t> &pcm = room.legs[s].pcm;
                    for (int i = 0; i < n; ++i) {
                        int v = (int)mix[i] + (i < (int)pcm.size() ? pcm[(size_t)i] : 0);
                        mix[i] = clip16(v);
                    }
                }
                if (!any) continue;
                inject_pcm(room.legs[d], mix, n);
            }
            for (size_t i = 0; i < nlegs; ++i)
                room.legs[i].have = false;
        }
    }

    void inject_pcm(ConfLeg &L, const int16_t *pcm, int n) {
        if (!agent_ || n <= 0) return;
        if (n > 160) n = 160;
        uint8_t payload[160];
        for (int i = 0; i < n; ++i) {
            payload[i] = (L.pt == 0)
                ? telephony::G711Codec::linear_to_ulaw(pcm[i])
                : telephony::G711Codec::linear_to_alaw(pcm[i]);
        }
        SharedBuffer::Pointer buf = new SharedBuffer(12 + (size_t)n);
        uint8_t *p = buf->bytes().begin();
        p[0] = 0x80;
        p[1] = L.pt;
        uint16_t seq = htons_u16(L.seq++);
        memcpy(p + 2, &seq, 2);
        uint32_t ts = hton_u32(L.ts); L.ts += (uint32_t)n;
        memcpy(p + 4, &ts, 4);
        uint32_t ssrc = hton_u32(L.ssrc);
        memcpy(p + 8, &ssrc, 4);
        memcpy(p + 12, payload, (size_t)n);
        agent_->inject_peer_rtp(L.call_id, buf, 12 + (size_t)n);
    }

    // RFC 2833 / telephone-event: 4-byte payload, event 0-15, end bit in byte 1.
    void maybe_dtmf(const std::string &call_id, LocalApp &a, uint8_t pt,
                   const uint8_t *payload, size_t len) {
        char digit = 0;
        if (!dtmf_digit(call_id, pt, payload, len, digit)) return;
        apply_digit(call_id, a, digit);
    }

    void apply_digit(const std::string &call_id, LocalApp &a, char digit) {
        if (a.last_digit_tick >= 0 && a.ticks - a.last_digit_tick < 8) return;
        a.last_digit_tick = a.ticks;
        if (a.mode == LocalApp::VM_PIN) {
            if (digit == '*') { a.pin_buf.clear(); return; }
            if (digit >= '0' && digit <= '9') a.pin_buf.push_back(digit);
            size_t need = a.pin.empty() ? 4 : a.pin.size();
            if (digit == '#' || a.pin_buf.size() >= need) {
                if (a.pin_buf == a.pin) {
                    vm_begin_play(a);
                    if (a.mode == LocalApp::NONE) {
                        if (agent_) agent_->end_call(call_id);
                        apps_.erase(call_id);
                    }
                } else {
                    a.pin_tries++;
                    a.pin_buf.clear();
                    if (a.pin_tries >= 3) {
                        if (agent_) agent_->end_call(call_id);
                        apps_.erase(call_id);
                    }
                }
            }
            return;
        }
        if (a.mode == LocalApp::VM_PLAY) {
            if (digit == '*') vm_next(call_id, a, true);
            else if (digit == '#') vm_next(call_id, a, false);
            return;
        }
        if (a.mode == LocalApp::FEATURE_COLLECT) {
            if (digit == '*') { a.pin_buf.clear(); return; }
            if (digit >= '0' && digit <= '9') a.pin_buf.push_back(digit);
            if (digit == '#' || a.pin_buf.size() >= 4) {
                std::string cid = call_id;
                std::string action = a.bot_name;
                std::string dest = a.pin_buf;
                apps_.erase(call_id);
                if (bot_done_ && !dest.empty()) bot_done_(cid, action, dest);
                else if (agent_) agent_->end_call(cid);
            }
            return;
        }
        std::string cid = call_id;
        std::string d(1, digit);
        apps_.erase(call_id);
        if (bot_done_) bot_done_(cid, "digit", d);
    }

    static uint16_t htons_u16(uint16_t v) { return (uint16_t)((v << 8) | (v >> 8)); }
    static uint32_t hton_u32(uint32_t v) {
        return (v << 24) | ((v << 8) & 0x00ff0000) | ((v >> 8) & 0x0000ff00) | (v >> 24);
    }

    void finish_vm_if_needed(const std::string &call_id, bool from_end) {
        std::map<std::string, LocalApp>::iterator it = apps_.find(call_id);
        if (it == apps_.end()) return;
        LocalApp &a = it->second;
        if (a.mode != LocalApp::VM_RECORD && a.mode != LocalApp::VM_GREET) return;
        a.wav.close();
        if (db_ && !a.path.empty()) {
            char sql[2048];
            std::string mailbox = db_->quote(a.mailbox);
            std::string caller = db_->quote(a.caller);
            std::string path = db_->quote(a.path);
            snprintf(sql, sizeof(sql),
                "INSERT INTO pbx_voicemail_message (box_id, caller, audio_path, duration_sec) "
                "SELECT box_id, %s, %s, %d FROM pbx_voicemail_box "
                "WHERE mailbox = %s AND tenant_id = %d LIMIT 1",
                caller.c_str(), path.c_str(), a.wav.duration_sec(),
                mailbox.c_str(), a.tenant_id);
            db_->exec_async(sql);
            if (vm_file_ && !a.path.empty())
                vm_file_(a.mailbox, a.path, true);
            if (mwi_) mwi_(a.mailbox);
            (void)from_end;
        }
    }

    IOService::Pointer io_;
    PgDatabase *db_;
    SIPAgent *agent_;
    std::string record_dir_, media_dir_;
    Timer::Pointer tick_;
    std::map<std::string, Rec> recs_;
    std::map<std::string, LocalApp> apps_;
    std::map<std::string, MediaDtmfEdge> dtmf_;
    std::map<std::string, uint8_t> rtp_pt_;
    std::map<uint32_t, ConfRoom> confs_;
    std::map<std::string, uint32_t> conf_index_;
    telephony::G722Codec g722_;
    BotDoneHandler bot_done_;
    MwiHandler mwi_;
    VmFileHandler vm_file_;
    uint16_t seq_;
    uint32_t ts_, ssrc_;
};

} // namespace sipgw

#endif
