// Random.h
#pragma once

#include <random>

class Random {
public:
  static float Float(float min = 0.0f, float max = 1.0f) {
    std::uniform_real_distribution<float> dist(min, max);
    return dist(GetEngine());
  }

  static int Int(int min, int max) {
    std::uniform_int_distribution<int> dist(min, max);
    return dist(GetEngine());
  }

private:
  static std::mt19937 &GetEngine() {
    static thread_local std::random_device rd;
    static thread_local std::mt19937 engine(rd());
    return engine;
  }
};