#include <array>
#include <cstdint>
#include <iostream>
#include <utility>

int constexpr FLR_WIDTH = 1024;
int constexpr VECTOR_SIZE = 1024;

struct FLR {
  static int constexpr NUM_BYTES = 1024 / 8; // 128
  std::array<std::uint8_t, NUM_BYTES> data;
};

template <int BITPACK_WIDTH> void BitUnpack() {
  int constexpr LANE_WIDTH = (BITPACK_WIDTH + 7) / 8;
  int constexpr NUM_LANES = FLR_WIDTH / LANE_WIDTH;
  int constexpr NUM_FLRS =
      BITPACK_WIDTH; // VECTOR_SIZE * FLR_WIDTH / BITPACK_WIDTH

  template for (constexpr int i : std::make_index_sequence<NUM_FLRS>{}) {}
}:

int main() {
  std::cout << "Hello, World!\n";
  return 0;
}