// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "font/catalog.h"
#include <iostream>
using namespace explorer;
int main(int argc, char** argv)
{
  if (argc != 5)
    return 2;
  {
    auto cfg = configuration();
    Request req{argv[1], argv[2], argv[4]};
    if (req.text == "@default")
      req.weight = req.width = req.slant = req.pixels = -1;
    else
      req.charset = !req.text.empty();
    req.trim = std::string(argv[3]) == "-s";
    auto m = match(cfg.get(), req);
    auto dump = [](const Font& f) { std::cout << f.file << "|" << f.index << "\n"; };
    if (std::string(argv[3]) == "best")
      dump(m.best);
    else
      for (auto& f : m.sorted)
        dump(f);
  }
  FcFini();
}
