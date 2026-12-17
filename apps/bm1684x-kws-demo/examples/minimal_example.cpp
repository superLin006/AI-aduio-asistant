// 最小 SDK 接入示例（CPU 推理）：注册两个关键词及各自业务回调，
// 从 stdin 读取 16 kHz 单声道 s16le 裸 PCM。
//
// 用法:
//   cat raw_16k_s16le.pcm | ./keyword_register_example models/onnx
//
// 编译（在交付包根目录）:
//   g++ -std=c++17 -I include sdk_example/keyword_register_example.cpp \
//     -L lib -lbmkws -Wl,-rpath,'$ORIGIN/../lib' \
//     -o sdk_example/keyword_register_example

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <unistd.h>

#include "keyword_detector.h"

namespace {

void OnLightOn(const bm_kws::KeywordEvent &event) {
  std::printf("[BUSINESS] 打开灯光 (id=%s keyword=%s at=%.2fs)\n",
              event.id.c_str(), event.keyword.c_str(), event.time_seconds);
  std::fflush(stdout);
  // 接入方在此调用实际业务接口，例如控制继电器 / 发消息。
}

void OnAlarm(const bm_kws::KeywordEvent &event) {
  std::printf("[BUSINESS] 开始报警 (id=%s keyword=%s at=%.2fs)\n",
              event.id.c_str(), event.keyword.c_str(), event.time_seconds);
  std::fflush(stdout);
  // 接入方在此执行报警业务。
}

}  // namespace

int main(int argc, char **argv) {
  bm_kws::DetectorConfig config;
  config.model_dir = argc > 1 ? argv[1] : "models/onnx";
  try {
    bm_kws::KeywordDetector detector(config);
    detector.RegisterKeyword("light_on", "d ǎ k āi d ēng g uāng @打开灯光",
                             OnLightOn);
    detector.RegisterKeyword("alarm", "k āi sh ǐ b ào j ǐng @开始报警",
                             OnAlarm);
    detector.Start();

    // 16 kHz mono s16le PCM from stdin, 3200 bytes (100 ms) per read.
    alignas(int16_t) unsigned char raw[3200];
    size_t filled = 0;
    while (true) {
      ssize_t n = read(STDIN_FILENO, raw + filled, sizeof(raw) - filled);
      if (n < 0) {
        if (errno == EINTR) continue;
        std::fprintf(stderr, "read failed: %s\n", std::strerror(errno));
        return 1;
      }
      if (n == 0) break;
      filled += static_cast<size_t>(n);
      int32_t samples = static_cast<int32_t>(filled / 2);
      if (samples == 0) continue;
      detector.FeedPcm16(reinterpret_cast<const int16_t *>(raw), samples);
      size_t consumed = static_cast<size_t>(samples) * 2;
      if (filled > consumed) raw[0] = raw[consumed];
      filled -= consumed;
    }
    detector.Flush();
  } catch (const std::exception &e) {
    std::fprintf(stderr, "ERROR: %s\n", e.what());
    return 1;
  }
  return 0;
}
