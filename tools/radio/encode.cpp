#include "audio_format.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

// The bake script supplies native-endian, stereo float32 samples at 48 kHz.
int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: encode input.f32 output.mop\n";
        return 2;
    }
    try {
        const auto size = std::filesystem::file_size(argv[1]);
        if (size == 0 || size % (2 * sizeof(float)) != 0)
            throw std::runtime_error("Incomplete stereo input");
        std::vector<float> samples(size / sizeof(float));
        std::ifstream input(argv[1], std::ios::binary);
        if (!input.read(reinterpret_cast<char*>(samples.data()), size))
            throw std::runtime_error("Could not read PCM input");
        auto encoded = iron::audio::encodeOpusScore(samples);
        std::ofstream output(argv[2], std::ios::binary);
        output.exceptions(std::ios::badbit | std::ios::failbit);
        output.write(reinterpret_cast<const char*>(encoded.data()), encoded.size());
        output.close();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
