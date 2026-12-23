// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <dali-ui-foundation/public-api/views/canvas/canvas-view.h>
namespace explorer
{
struct Inspection;
void navigation(Dali::Ui::CanvasView view, int page);
void guides(Dali::Ui::CanvasView view, const Inspection& g);
} // namespace explorer
