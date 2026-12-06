/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "data/data_msg_id.h"

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace HistoryView::Controls {

void ShowReplyMessagePreview(
	std::shared_ptr<ChatHelpers::Show> show,
	FullMsgId sourceId);

} // namespace HistoryView::Controls
