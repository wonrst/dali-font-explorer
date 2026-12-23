// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "font/face.h"
#include <iostream>
using namespace explorer;
int main(int argc, char** argv)
{
  if (argc != 8)
    return 2;
  Font font;
  font.file = argv[1];
  font.index = std::stoi(argv[2]);
  Face face(font, 32);
  Params params{argv[3], argv[4], argv[5], argv[6], {}, 32, 0};
  auto result = face.shape(argv[7], params);
  std::cout << face.pixels() << "\n";
  for (auto& g : result.glyphs)
    std::cout << g.id << " " << g.cluster << " " << g.ax << " " << g.ay << " " << g.dx << " " << g.dy << "\n";
}
