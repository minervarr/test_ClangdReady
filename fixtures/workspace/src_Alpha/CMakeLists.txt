cmake_minimum_required(VERSION 3.20)
project(alpha C CXX)
add_library(alpha STATIC src/alpha.cc src/util.c)
target_include_directories(alpha PUBLIC include)
