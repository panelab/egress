#pragma once

// Equirectangular land mask and country label points (generated, see tools/gen_world.py).
namespace world {

struct CountryPoint {
    const char *iso;
    float lat;
    float lon;
};

extern const int kCols;
extern const int kRows;
extern const double kStep;
extern const double kLatTop;
extern const double kLatBottom;
extern const unsigned char kLand[]; // kCols * kRows bits, row-major, LSB first
extern const CountryPoint kCountries[];
extern const int kCountryCount;

inline bool isLand(int col, int row)
{
    const int i = row * kCols + col;
    return (kLand[i >> 3] >> (i & 7)) & 1;
}

} // namespace world
