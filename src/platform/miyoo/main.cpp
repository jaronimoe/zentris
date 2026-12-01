// Zentris on the Miyoo Mini (Onion OS): the game core drawn straight into the Linux
// framebuffer (/dev/fb0), buttons read from /dev/input/event0, sound written to OSS
// /dev/dsp. No SDL, nothing to link but libc, and the screen size comes from the driver, so
// the same build fits the 640x480 models and the v4's 750x560.
//
// Sound: Onion starts every app with libpadsp.so preloaded, which hands what is written to
// /dev/dsp on to its audioserver (the one owner of the audio hardware). The chip plays 8,
// 16, 32 or 48 kHz only, so the soundtrack renders at 48 kHz, in stereo like Onion's own
// RetroArch driver. No device means no sound; the game runs anyway.
//
// Usage: zentris [--records PATH] [--no-rotate]
//   --records    where the records live (default: zentris_records.txt in the current folder;
//                launch.sh runs from the app's folder)
//   --no-rotate  draw the image the way memory is laid out. By default it is turned 180°,
//                because the Miyoo Mini's panel shows its framebuffer upside down.

#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/soundcard.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "core/game.h"
#include "core/game_sound.h"
#include "core/gfx.h"
#include "core/next_window.h"
#include "core/oracle_speech.h"
#include "core/render.h"
#include "core/soundtrack.h"
#include "platform/common/file_storage.h"
#include "platform/miyoo/audio_pump.h"
#include "platform/miyoo/miyoo_input.h"
#include "platform/miyoo/screen_blit.h"

namespace {

volatile sig_atomic_t g_quit = 0;

void on_signal(int) { g_quit = 1; }

uint64_t now_ns() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<uint64_t>(ts.tv_sec) * 1000000000ull + static_cast<uint64_t>(ts.tv_nsec);
}

void sleep_until(uint64_t t_ns) {
  timespec ts;
  ts.tv_sec = static_cast<time_t>(t_ns / 1000000000ull);
  ts.tv_nsec = static_cast<long>(t_ns % 1000000000ull);
  while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, nullptr) == EINTR && !g_quit) {
  }
}

// The framebuffer: up to two pages in one mapping, flipped by panning when the driver
// allows it, else drawn in place.
class Screen {
 public:
  bool open(bool rotate180) {
    fd_ = ::open("/dev/fb0", O_RDWR);
    if (fd_ < 0) return fail("open /dev/fb0");
    if (ioctl(fd_, FBIOGET_VSCREENINFO, &var_) < 0) return fail("FBIOGET_VSCREENINFO");
    if (ioctl(fd_, FBIOGET_FSCREENINFO, &fix_) < 0) return fail("FBIOGET_FSCREENINFO");
    saved_var_ = var_;

    const int bpp = static_cast<int>(var_.bits_per_pixel);
    if (bpp != 16 && bpp != 32) {
      std::fprintf(stderr, "unsupported framebuffer depth: %d bpp\n", bpp);
      return false;
    }
    format_.bytes = bpp / 8;
    format_.r_off = static_cast<int>(var_.red.offset);
    format_.r_len = static_cast<int>(var_.red.length);
    format_.g_off = static_cast<int>(var_.green.offset);
    format_.g_len = static_cast<int>(var_.green.length);
    format_.b_off = static_cast<int>(var_.blue.offset);
    format_.b_len = static_cast<int>(var_.blue.length);
    format_.a_off = static_cast<int>(var_.transp.offset);
    format_.a_len = static_cast<int>(var_.transp.length);
    rotate180_ = rotate180;

    size_ = fix_.smem_len;
    mem_ = static_cast<uint8_t*>(mmap(nullptr, size_, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0));
    if (mem_ == MAP_FAILED) {
      mem_ = nullptr;
      return fail("mmap /dev/fb0");
    }

    const size_t page_bytes = static_cast<size_t>(fix_.line_length) * var_.yres;
    pages_ = var_.yres_virtual >= 2 * var_.yres && size_ >= 2 * page_bytes ? 2 : 1;
    std::fprintf(stderr,
                 "fb0: %ux%u (virtual %ux%u), %d bpp, stride %u, rgba %d/%d %d/%d %d/%d %d/%d, "
                 "%d page(s), rotate %s\n",
                 var_.xres, var_.yres, var_.xres_virtual, var_.yres_virtual, bpp, fix_.line_length,
                 format_.r_off, format_.r_len, format_.g_off, format_.g_len, format_.b_off,
                 format_.b_len, format_.a_off, format_.a_len, pages_, rotate180 ? "180" : "off");

    for (int i = 0; i < pages_; ++i) zentris::miyoo::clear_page(page(i));
    back_ = pages_ == 2 ? 1 : 0;
    show(0);
    return true;
  }

  // The page to draw into next.
  zentris::miyoo::ScreenPage back() const { return page(back_); }

  // Shows the page just drawn.
  void flip() {
    if (pages_ < 2) return;
    show(back_);
    back_ ^= 1;
  }

  void close() {
    if (mem_) {
      zentris::miyoo::clear_page(page(0));
      munmap(mem_, size_);
      mem_ = nullptr;
    }
    if (fd_ >= 0) {
      saved_var_.yoffset = 0;
      ioctl(fd_, FBIOPUT_VSCREENINFO, &saved_var_);
      ::close(fd_);
      fd_ = -1;
    }
  }

 private:
  bool fail(const char* what) {
    std::fprintf(stderr, "%s: %s\n", what, std::strerror(errno));
    return false;
  }

  zentris::miyoo::ScreenPage page(int i) const {
    return {mem_ + static_cast<size_t>(i) * fix_.line_length * var_.yres,
            static_cast<int>(fix_.line_length), static_cast<int>(var_.xres),
            static_cast<int>(var_.yres), format_, rotate180_};
  }

  void show(int i) {
    var_.yoffset = static_cast<uint32_t>(i) * var_.yres;
    if (ioctl(fd_, FBIOPAN_DISPLAY, &var_) < 0 && ioctl(fd_, FBIOPUT_VSCREENINFO, &var_) < 0) {
      // Panning doesn't work here: from now on draw straight into the visible page.
      std::fprintf(stderr, "can't pan the framebuffer (%s); drawing in place\n",
                   std::strerror(errno));
      pages_ = 1;
      back_ = 0;
      var_.yoffset = 0;
      ioctl(fd_, FBIOPUT_VSCREENINFO, &var_);
    }
  }

  int fd_ = -1;
  fb_var_screeninfo var_{};
  fb_var_screeninfo saved_var_{};
  fb_fix_screeninfo fix_{};
  zentris::miyoo::PixelFormat format_;
  bool rotate180_ = true;
  uint8_t* mem_ = nullptr;
  size_t size_ = 0;
  int pages_ = 1;
  int back_ = 0;
};

// libpadsp catches open() but not open64(), which 64-bit file offsets would turn it into.
#if defined(_FILE_OFFSET_BITS) && _FILE_OFFSET_BITS == 64
#error "build with 32-bit file offsets, or libpadsp won't see /dev/dsp being opened"
#endif

// OSS output, kept topped up from the main loop by an AudioPump: non-blocking writes, about
// 60 ms queued here (audioserver adds its own buffering after that).
class Speaker {
 public:
  static constexpr int kWantRate = 48000;
  static constexpr int kTargetMs = 60;

  bool open() {
    fd_ = ::open("/dev/dsp", O_WRONLY | O_NONBLOCK);
    if (fd_ < 0) return fail("open /dev/dsp");
    int frag = (16 << 16) | 10;  // 16 fragments of 1 KB: ~85 ms at 48 kHz stereo; only a hint
    if (ioctl(fd_, SNDCTL_DSP_SETFRAGMENT, &frag) < 0)
      std::fprintf(stderr, "dsp: can't set the fragment size (%s)\n", std::strerror(errno));
    int format = AFMT_S16_LE;
    channels_ = 2;
    rate_ = kWantRate;
    if (ioctl(fd_, SNDCTL_DSP_SETFMT, &format) < 0) return fail("SNDCTL_DSP_SETFMT");
    if (format != AFMT_S16_LE) {
      std::fprintf(stderr, "dsp: no 16-bit output (format %#x)\n", format);
      close();
      return false;
    }
    if (ioctl(fd_, SNDCTL_DSP_CHANNELS, &channels_) < 0) return fail("SNDCTL_DSP_CHANNELS");
    if (ioctl(fd_, SNDCTL_DSP_SPEED, &rate_) < 0) return fail("SNDCTL_DSP_SPEED");
    if (channels_ < 1 || channels_ > 2 || rate_ < 8000) {
      std::fprintf(stderr, "dsp: unusable output (%d channels, %d Hz)\n", channels_, rate_);
      close();
      return false;
    }
    audio_buf_info info;
    has_space_ = ioctl(fd_, SNDCTL_DSP_GETOSPACE, &info) == 0;
    std::fprintf(stderr, "dsp: %d Hz, %d channel(s), buffer %s\n", rate_, channels_,
                 has_space_ ? (std::to_string(info.fragstotal) + " x " +
                               std::to_string(info.fragsize) + " bytes").c_str()
                            : "size unknown (pacing by the clock)");
    return true;
  }

  int rate() const { return rate_; }
  int channels() const { return channels_; }

  // Tops the device up from `music`. Call once per pass, after the game ticks.
  void feed(zentris::miyoo::AudioPump& pump, zentris::Soundtrack& music, uint64_t now) {
    if (fd_ < 0) return;
    zentris::miyoo::DspSpace space;
    audio_buf_info info;
    const bool known = has_space_ && ioctl(fd_, SNDCTL_DSP_GETOSPACE, &info) == 0;
    if (known) space = {info.bytes, info.fragstotal * info.fragsize};
    const int frames = pump.frames_wanted(known ? &space : nullptr, now);
    if (frames > 0) {
      static int16_t mono[zentris::miyoo::AudioPump::kMaxFrames];
      music.render(mono, frames);
      pump.push(mono, frames);
    }
    if (pump.pending_bytes() > 0) {
      const ssize_t n = write(fd_, pump.pending(), static_cast<size_t>(pump.pending_bytes()));
      if (n > 0) {
        pump.consumed(static_cast<int>(n), now);
      } else if (n < 0 && errno != EAGAIN && errno != EINTR && !write_failed_) {
        write_failed_ = true;  // say so once; keep trying
        std::fprintf(stderr, "write /dev/dsp: %s\n", std::strerror(errno));
      }
    }
  }

  void close() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
  }

 private:
  bool fail(const char* what) {
    std::fprintf(stderr, "%s: %s (no sound)\n", what, std::strerror(errno));
    close();
    return false;
  }

  int fd_ = -1;
  int rate_ = kWantRate;
  int channels_ = 2;
  bool has_space_ = false;
  bool write_failed_ = false;
};

}  // namespace

int main(int argc, char** argv) {
  std::string records_path = "zentris_records.txt";
  bool rotate180 = true;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--records") == 0 && i + 1 < argc) {
      records_path = argv[++i];
    } else if (std::strcmp(argv[i], "--no-rotate") == 0) {
      rotate180 = false;
    } else {
      std::fprintf(stderr, "usage: %s [--records PATH] [--no-rotate]\n", argv[0]);
      return 2;
    }
  }

  signal(SIGTERM, on_signal);
  signal(SIGINT, on_signal);
  signal(SIGHUP, on_signal);

  Screen screen;
  if (!screen.open(rotate180)) {
    screen.close();
    return 1;
  }

  const int input_fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
  if (input_fd < 0) {
    std::fprintf(stderr, "open /dev/input/event0: %s\n", std::strerror(errno));
    screen.close();
    return 1;
  }

  Speaker speaker;
  const bool sound_on = speaker.open();

  static uint16_t pixels[zentris::kScreenW * zentris::kScreenH];
  zentris::Framebuffer fb{pixels, zentris::kScreenW, zentris::kScreenH};
  zentris::FileStorage storage(records_path);
  zentris::Game game(static_cast<uint32_t>(now_ns()) ^ 0xA5A5A5A5u, &storage);
  zentris::MysteryNextWindow next;
  zentris::OracleSpeech speech;
  zentris::RenderOptions options;
  zentris::miyoo::set_help_controls(options);
  zentris::miyoo::MiyooInput input;
  zentris::Soundtrack music(sound_on ? speaker.rate() : zentris::Soundtrack::kSampleRate);
  zentris::GameSound sound(music);
  zentris::miyoo::AudioPump pump(speaker.rate(), speaker.channels(), Speaker::kTargetMs);
  bool muted = false;

  constexpr uint64_t kStepNs = 1000000000ull / zentris::kTicksPerSecond;
  // Longer than this between passes means the device slept (Onion stops the app with
  // SIGSTOP when the screen goes off): a game in progress comes back paused.
  constexpr uint64_t kSleptNs = 500000000ull;
  uint64_t last = now_ns();
  uint64_t next_frame = last;
  uint64_t accumulator = 0;

  while (!g_quit) {
    input_event ev;
    while (read(input_fd, &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev)))
      if (ev.type == EV_KEY) input.key_event(ev.code, ev.value);

    const zentris::miyoo::InputFrame in = input.frame(game.state());
    if (in.exit) break;
    if (in.toggle_sound) {
      muted = !muted;
      music.set_volume(muted ? 0.0f : 1.0f);
    }

    const uint64_t now = now_ns();
    const uint64_t gap = now - last;
    last = now;
    if (gap > kSleptNs) {
      if (game.state() == zentris::GameState::Playing) {
        game.tick(zentris::kPause);
        sound.update(game);
      }
      accumulator = 0;
      next_frame = now;
    } else {
      accumulator += gap;
    }
    if (accumulator > 5 * kStepNs) accumulator = 5 * kStepNs;  // don't spiral after a stall
    while (accumulator >= kStepNs) {
      game.tick(in.held);
      next.tick();
      speech.tick(game);
      sound.update(game);
      accumulator -= kStepNs;
    }
    speaker.feed(pump, music, now_ns());

    zentris::render(game, next, speech, fb, options);
    zentris::miyoo::draw_frame(fb, screen.back());
    screen.flip();

    next_frame += kStepNs;
    const uint64_t after = now_ns();
    if (next_frame < after) next_frame = after;  // fell behind: don't try to catch up
    sleep_until(next_frame);
  }

  close(input_fd);
  speaker.close();
  screen.close();
  return 0;
}
