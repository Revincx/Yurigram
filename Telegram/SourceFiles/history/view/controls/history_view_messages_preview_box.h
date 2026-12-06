/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "data/data_msg_id.h"
#include "rpl/producer.h"

class History;

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Data {
class Thread;
} // namespace Data

namespace HistoryView::Controls {

struct MessagesPreviewArgs {
	std::shared_ptr<ChatHelpers::Show> show;
	MessageIdsList ids;
	Data::Thread *thread = nullptr;
	History *history = nullptr;
	rpl::producer<QString> title;
	rpl::producer<QString> bottomNotice;
	rpl::producer<QString> emptyText;
	bool expandGroups = true;
	bool scrollToBottom = false;
};

void ShowMessagesPreview(MessagesPreviewArgs &&args);

void ShowReplyMessagePreview(
	std::shared_ptr<ChatHelpers::Show> show,
	FullMsgId sourceId);

} // namespace HistoryView::Controls
