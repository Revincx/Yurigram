/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/controls/history_view_messages_preview_box.h"

#include "chat_helpers/compose/compose_show.h"
#include "core/application.h"
#include "data/data_forum_topic.h"
#include "data/data_groups.h"
#include "data/data_media_types.h"
#include "data/data_message_reactions.h"
#include "data/data_messages.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "data/data_user.h"
#include "dialogs/dialogs_key.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_list_widget.h"
#include "history/view/reactions/history_view_reactions_button.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_theme.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "ui/vertical_list.h"
#include "window/section_widget.h"
#include "window/themes/window_theme.h"
#include "window/window_session_controller.h"

#include "styles/style_chat.h"
#include "styles/style_layers.h"

namespace HistoryView::Controls {
namespace {

struct MessagesPreviewConfig {
	MessageIdsList ids;
	std::vector<not_null<HistoryItem*>> ownedItems;
	History *sourceHistory = nullptr;
	PeerId topicCreatorId = 0;
	MsgId topicRootId = 0;
	PeerId monoforumPeerId = 0;
	Context context = Context::ChatPreview;
	bool usePeerTheme = false;
	bool applyCopyRestrictions = true;
	bool scrollToBottom = false;
	Fn<void(not_null<HistoryItem*>)> onItemViewRefresh;
};

[[nodiscard]] MessageIdsList NormalizePreviewIds(
		not_null<Data::Session*> owner,
		const MessageIdsList &ids,
		bool expandGroups) {
	auto result = MessageIdsList();
	auto seen = base::flat_set<FullMsgId>();
	result.reserve(ids.size());
	const auto push = [&](FullMsgId id) {
		if (seen.emplace(id).second) {
			result.push_back(id);
		}
	};
	for (const auto &id : ids) {
		const auto item = owner->message(id);
		if (!item || item->isEmpty()) {
			continue;
		}
		if (expandGroups) {
			if (const auto group = owner->groups().find(item)) {
				for (const auto &member : group->items) {
					push(member->fullId());
				}
				continue;
			}
		}
		push(id);
	}
	return result;
}

class MessagesPreviewWrap final
	: public Ui::RpWidget
	, private WindowListDelegate {
public:
	MessagesPreviewWrap(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		MessagesPreviewConfig &&config);
	~MessagesPreviewWrap();

	void setInnerFocus();

private:
	void visibleTopBottomUpdated(int top, int bottom) override;

	Context listContext() override;
	bool listScrollTo(int top, bool syntetic = true) override;
	void listCancelRequest() override;
	void listDeleteRequest() override;
	void listTryProcessKeyInput(not_null<QKeyEvent*> e) override;
	rpl::producer<Data::MessagesSlice> listSource(
		Data::MessagePosition aroundId,
		int limitBefore,
		int limitAfter) override;
	bool listAllowsMultiSelect() override;
	bool listIsItemGoodForSelection(not_null<HistoryItem*> item) override;
	bool listIsLessInOrder(
		not_null<HistoryItem*> first,
		not_null<HistoryItem*> second) override;
	void listSelectionChanged(SelectedItems &&items) override;
	void listMarkReadTill(not_null<HistoryItem*> item) override;
	void listMarkContentsRead(
		const base::flat_set<not_null<HistoryItem*>> &items) override;
	MessagesBarData listMessagesBar(
		const std::vector<not_null<Element*>> &elements,
		bool markLastAsRead) override;
	void listContentRefreshed() override;
	void listUpdateDateLink(
		ClickHandlerPtr &link,
		not_null<Element*> view) override;
	bool listElementHideReply(not_null<const Element*> view) override;
	bool listElementShownUnread(not_null<const Element*> view) override;
	bool listIsGoodForAroundPosition(not_null<const Element*> view) override;
	void listSendBotCommand(
		const QString &command,
		const FullMsgId &context) override;
	void listSearch(
		const QString &query,
		const FullMsgId &context) override;
	void listHandleViaClick(not_null<UserData*> bot) override;
	not_null<Ui::ChatTheme*> listChatTheme() override;
	CopyRestrictionType listCopyRestrictionType(HistoryItem *item) override;
	CopyRestrictionType listCopyMediaRestrictionType(
		not_null<HistoryItem*> item) override;
	CopyRestrictionType listSelectRestrictionType() override;
	auto listAllowedReactionsValue()
		-> rpl::producer<Data::AllowedReactions> override;
	void listShowPremiumToast(not_null<DocumentData*> document) override;
	void listOpenPhoto(
		not_null<PhotoData*> photo,
		FullMsgId context) override;
	void listOpenDocument(
		not_null<DocumentData*> document,
		FullMsgId context,
		bool showInMediaView) override;
	void listPaintEmpty(
		Painter &p,
		const Ui::ChatPaintContext &context) override;
	QString listElementAuthorRank(not_null<const Element*> view) override;
	bool listElementHideTopicButton(not_null<const Element*> view) override;
	History *listTranslateHistory() override;
	void listAddTranslatedItems(
		not_null<TranslateTracker*> tracker) override;

	not_null<QWidget*> listEmojiInteractionsParent() override;
	not_null<const Ui::ChatStyle*> listChatStyle() override;
	rpl::producer<bool> listChatWideValue() override;
	std::unique_ptr<Reactions::Manager> listMakeReactionsManager(
		QWidget *wheelEventsTarget,
		Fn<void(QRect)> update) override;
	void listVisibleAreaUpdated() override;
	bool listAnimationsPaused() override;
	Ui::MessageSendingAnimationController *listSendingAnimation() override;
	Ui::ChatPaintContext listPreparePaintContext(
		Ui::ChatPaintContextArgs &&args) override;
	bool listMarkingContentRead() override;
	bool listIgnorePaintEvent(QWidget *w, QPaintEvent *e) override;
	void listWindowSetInnerFocus() override;
	bool listAllowsDragForward() override;
	bool listThanosEffectEnabled() const override;

	void rebuildOrder(const MessageIdsList &ids);

	const not_null<Ui::GenericBox*> _box;
	const not_null<Main::Session*> _session;
	History * const _sourceHistory = nullptr;
	const PeerId _topicCreatorId = 0;
	const MsgId _topicRootId = 0;
	const PeerId _monoforumPeerId = 0;
	const Context _context = Context::ChatPreview;
	const bool _applyCopyRestrictions = true;
	const bool _scrollToBottom = false;
	const Fn<void(not_null<HistoryItem*>)> _onItemViewRefresh;

	std::shared_ptr<Ui::ChatTheme> _theme;
	const std::unique_ptr<Ui::ChatStyle> _style;
	rpl::variable<MessageIdsList> _ids;
	base::flat_map<FullMsgId, int> _order;
	base::flat_set<not_null<HistoryItem*>> _ownedItems;
	base::unique_qptr<ListWidget> _list;
	int _visibleTop = 0;
	int _visibleBottom = 0;
	bool _viewerInited = false;

};

MessagesPreviewWrap::MessagesPreviewWrap(
	not_null<Ui::GenericBox*> box,
	not_null<Window::SessionController*> controller,
	MessagesPreviewConfig &&config)
: RpWidget(box)
, WindowListDelegate(controller)
, _box(box)
, _session(&controller->session())
, _sourceHistory(config.sourceHistory)
, _topicCreatorId(config.topicCreatorId)
, _topicRootId(config.topicRootId)
, _monoforumPeerId(config.monoforumPeerId)
, _context(config.context)
, _applyCopyRestrictions(config.applyCopyRestrictions)
, _scrollToBottom(config.scrollToBottom)
, _onItemViewRefresh(std::move(config.onItemViewRefresh))
, _style(std::make_unique<Ui::ChatStyle>(_session->colorIndicesValue()))
, _ids(std::move(config.ids))
, _ownedItems(begin(config.ownedItems), end(config.ownedItems)) {
	rebuildOrder(_ids.current());

	if (config.usePeerTheme && _sourceHistory) {
		Window::ChatThemeValueFromPeer(
			controller,
			_sourceHistory->peer
		) | rpl::on_next([=](std::shared_ptr<Ui::ChatTheme> &&theme) {
			_theme = std::move(theme);
			_style->apply(_theme.get());
			update();
			if (_list) {
				_list->update();
			}
			_box->update();
		}, lifetime());
	}
	if (!_theme) {
		_theme = Window::Theme::DefaultChatThemeOn(lifetime());
		_style->apply(_theme.get());
	}

	_list = base::make_unique_q<ListWidget>(
		this,
		_session,
		static_cast<ListDelegate*>(this));
	const auto topMargin = st::msgMargin.bottom();
	_list->move(0, topMargin);
	_list->show();

	if (_onItemViewRefresh) {
		_session->data().itemViewRefreshRequest(
		) | rpl::on_next([=](not_null<const HistoryItem*> refreshed) {
			if (!_list) {
				return;
			}
			const auto id = refreshed->fullId();
			if (_order.contains(id)) {
				if (const auto item = _session->data().message(id)) {
					_onItemViewRefresh(item);
				}
			}
		}, lifetime());
	}

	_session->data().itemRemoved(
	) | rpl::on_next([=](not_null<const HistoryItem*> removed) {
		if (!_list) {
			return;
		}
		_ownedItems.erase(const_cast<HistoryItem*>(removed.get()));
		const auto id = removed->fullId();
		if (!_order.contains(id)) {
			return;
		}
		auto ids = _ids.current();
		ids.erase(ranges::remove(ids, id), end(ids));
		if (ids.empty()) {
			_box->closeBox();
			return;
		}
		rebuildOrder(ids);
		_ids = std::move(ids);
	}, lifetime());

	_list->heightValue(
	) | rpl::on_next([=](int height) {
		const auto fullHeight = topMargin + height;
		resize(width(), fullHeight);
		setChildVisibleTopBottom(
			_list.get(),
			_visibleTop,
			(_visibleBottom > _visibleTop) ? _visibleBottom : fullHeight);
	}, lifetime());

	widthValue(
	) | rpl::filter([=](int width) {
		return width > st::msgMinWidth;
	}) | rpl::on_next([=](int width) {
		_list->resizeToWidth(width, 0);
		if (!_viewerInited) {
			_viewerInited = true;
			if (!_scrollToBottom) {
				_list->overrideInitialScroll([] { return true; });
			}
			_list->refreshViewer();
			if (_onItemViewRefresh) {
				for (const auto &id : _ids.current()) {
					if (const auto item = _session->data().message(id)) {
						_onItemViewRefresh(item);
					}
				}
			}
		}
	}, lifetime());

	_box->setAttribute(Qt::WA_OpaquePaintEvent, false);
	_box->paintRequest() | rpl::on_next([=](QRect clip) {
		const auto geometry = Ui::MapFrom(_box, this, rect());
		const auto fill = geometry.intersected(clip);
		if (!fill.isEmpty()) {
			auto p = QPainter(_box);
			p.setClipRect(fill);
			Window::SectionWidget::PaintBackground(
				p,
				_theme.get(),
				QSize(_box->width(), _box->window()->height()),
				fill);
		}
	}, lifetime());
}

MessagesPreviewWrap::~MessagesPreviewWrap() {
	_list = nullptr;
	auto owned = base::take(_ownedItems);
	for (const auto &item : owned) {
		item->destroy();
	}
}

void MessagesPreviewWrap::setInnerFocus() {
	if (_list) {
		_list->setFocus();
	}
}

void MessagesPreviewWrap::rebuildOrder(const MessageIdsList &ids) {
	_order.clear();
	_order.reserve(ids.size());
	for (auto i = 0; i != int(ids.size()); ++i) {
		_order.emplace(ids[i], i);
	}
}

void MessagesPreviewWrap::visibleTopBottomUpdated(int top, int bottom) {
	_visibleTop = top;
	_visibleBottom = bottom;
	if (_list) {
		setChildVisibleTopBottom(_list.get(), top, bottom);
	}
}

Context MessagesPreviewWrap::listContext() {
	return _context;
}

bool MessagesPreviewWrap::listScrollTo(int top, bool syntetic) {
	if (!_list) {
		return false;
	}
	if (syntetic && top >= ScrollMax) {
		if (!_scrollToBottom) {
			return false;
		}
		_box->scrollToY(height());
		return true;
	}
	const auto target = (top > 0) ? (top + st::msgMargin.bottom()) : 0;
	if (_visibleTop == target) {
		return false;
	}
	_box->scrollToY(target);
	return true;
}

void MessagesPreviewWrap::listCancelRequest() {
	_box->closeBox();
}

void MessagesPreviewWrap::listDeleteRequest() {
}

void MessagesPreviewWrap::listTryProcessKeyInput(not_null<QKeyEvent*> e) {
}

rpl::producer<Data::MessagesSlice> MessagesPreviewWrap::listSource(
		Data::MessagePosition aroundId,
		int limitBefore,
		int limitAfter) {
	return _ids.value() | rpl::map([](const MessageIdsList &ids) {
		if (ids.empty()) {
			return Data::MessagesSlice{};
		}
		return Data::MessagesSlice{
			.ids = ids,
			.nearestToAround = ids.back(),
			.skippedBefore = 0,
			.skippedAfter = 0,
			.fullCount = int(ids.size()),
		};
	});
}

bool MessagesPreviewWrap::listAllowsMultiSelect() {
	return false;
}

bool MessagesPreviewWrap::listIsItemGoodForSelection(
		not_null<HistoryItem*> item) {
	return false;
}

bool MessagesPreviewWrap::listIsLessInOrder(
		not_null<HistoryItem*> first,
		not_null<HistoryItem*> second) {
	const auto i = _order.find(first->fullId());
	const auto j = _order.find(second->fullId());
	if (i != end(_order) && j != end(_order)) {
		return i->second < j->second;
	}
	return first->position() < second->position();
}

void MessagesPreviewWrap::listSelectionChanged(SelectedItems &&items) {
}

void MessagesPreviewWrap::listMarkReadTill(not_null<HistoryItem*> item) {
}

void MessagesPreviewWrap::listMarkContentsRead(
		const base::flat_set<not_null<HistoryItem*>> &items) {
}

MessagesBarData MessagesPreviewWrap::listMessagesBar(
		const std::vector<not_null<Element*>> &elements,
		bool markLastAsRead) {
	return {};
}

void MessagesPreviewWrap::listContentRefreshed() {
}

void MessagesPreviewWrap::listUpdateDateLink(
		ClickHandlerPtr &link,
		not_null<Element*> view) {
}

bool MessagesPreviewWrap::listElementHideReply(not_null<const Element*> view) {
	if (!_topicRootId) {
		return false;
	}
	if (const auto reply = view->data()->Get<HistoryMessageReply>()) {
		return !reply->fields().manualQuote
			&& (reply->messageId() == _topicRootId);
	}
	return false;
}

bool MessagesPreviewWrap::listElementShownUnread(
		not_null<const Element*> view) {
	return false;
}

bool MessagesPreviewWrap::listIsGoodForAroundPosition(
		not_null<const Element*> view) {
	return true;
}

void MessagesPreviewWrap::listSendBotCommand(
		const QString &command,
		const FullMsgId &context) {
}

void MessagesPreviewWrap::listSearch(
		const QString &query,
		const FullMsgId &context) {
	const auto controller = listWindow();
	if (controller->openedFolder().current()) {
		controller->closeFolder();
	}
	controller->hideLayer();
	Core::App().hideMediaView();
	const auto inChat = (_sourceHistory && !_sourceHistory->peer->isUser())
		? Dialogs::Key(_sourceHistory)
		: Dialogs::Key();
	controller->searchMessages(query, inChat);
}

void MessagesPreviewWrap::listHandleViaClick(not_null<UserData*> bot) {
	listWindow()->showPeerHistory(
		bot->id,
		Window::SectionShow::Way::Forward);
}

not_null<Ui::ChatTheme*> MessagesPreviewWrap::listChatTheme() {
	return _theme.get();
}

CopyRestrictionType MessagesPreviewWrap::listCopyRestrictionType(
		HistoryItem *item) {
	if (!_applyCopyRestrictions) {
		return CopyRestrictionType::None;
	} else if (item) {
		return CopyRestrictionTypeFor(item->history()->peer, item);
	} else if (_sourceHistory) {
		return CopyRestrictionTypeFor(_sourceHistory->peer, nullptr);
	}
	return CopyRestrictionType::None;
}

CopyRestrictionType MessagesPreviewWrap::listCopyMediaRestrictionType(
		not_null<HistoryItem*> item) {
	if (!_applyCopyRestrictions) {
		return CopyRestrictionType::None;
	}
	return CopyMediaRestrictionTypeFor(item->history()->peer, item);
}

CopyRestrictionType MessagesPreviewWrap::listSelectRestrictionType() {
	if (!_applyCopyRestrictions || !_sourceHistory) {
		return CopyRestrictionType::None;
	}
	return SelectRestrictionTypeFor(_sourceHistory->peer);
}

auto MessagesPreviewWrap::listAllowedReactionsValue()
-> rpl::producer<Data::AllowedReactions> {
	return rpl::single(Data::AllowedReactions());
}

void MessagesPreviewWrap::listShowPremiumToast(
		not_null<DocumentData*> document) {
}

void MessagesPreviewWrap::listOpenPhoto(
		not_null<PhotoData*> photo,
		FullMsgId context) {
	listWindow()->openPhoto(photo, {
		.id = context,
		.topicRootId = _topicRootId,
		.monoforumPeerId = _monoforumPeerId,
	});
}

void MessagesPreviewWrap::listOpenDocument(
		not_null<DocumentData*> document,
		FullMsgId context,
		bool showInMediaView) {
	listWindow()->openDocument(document, showInMediaView, {
		.id = context,
		.topicRootId = _topicRootId,
		.monoforumPeerId = _monoforumPeerId,
	});
}

void MessagesPreviewWrap::listPaintEmpty(
		Painter &p,
		const Ui::ChatPaintContext &context) {
}

QString MessagesPreviewWrap::listElementAuthorRank(
		not_null<const Element*> view) {
	return (_topicCreatorId && view->data()->from()->id == _topicCreatorId)
		? tr::lng_topic_author_badge(tr::now)
		: QString();
}

bool MessagesPreviewWrap::listElementHideTopicButton(
		not_null<const Element*> view) {
	return (_topicRootId != 0) || !_sourceHistory;
}

History *MessagesPreviewWrap::listTranslateHistory() {
	return _sourceHistory;
}

void MessagesPreviewWrap::listAddTranslatedItems(
		not_null<TranslateTracker*> tracker) {
}

not_null<QWidget*> MessagesPreviewWrap::listEmojiInteractionsParent() {
	return this;
}

not_null<const Ui::ChatStyle*> MessagesPreviewWrap::listChatStyle() {
	return _style.get();
}

rpl::producer<bool> MessagesPreviewWrap::listChatWideValue() {
	return rpl::single(false);
}

std::unique_ptr<Reactions::Manager> MessagesPreviewWrap::listMakeReactionsManager(
		QWidget *wheelEventsTarget,
		Fn<void(QRect)> update) {
	return nullptr;
}

void MessagesPreviewWrap::listVisibleAreaUpdated() {
}

bool MessagesPreviewWrap::listAnimationsPaused() {
	return !window()->isActiveWindow();
}

Ui::MessageSendingAnimationController *MessagesPreviewWrap::listSendingAnimation() {
	return nullptr;
}

Ui::ChatPaintContext MessagesPreviewWrap::listPreparePaintContext(
		Ui::ChatPaintContextArgs &&args) {
	const auto visibleAreaTopLocal = mapFromGlobal(
		args.visibleAreaPositionGlobal).y();
	const auto visibleHeight = std::max(args.visibleAreaHeight, height());
	const auto area = QRect(
		0,
		args.visibleAreaTop,
		args.visibleAreaWidth,
		visibleHeight);
	const auto viewport = QRect(
		0,
		args.visibleAreaTop - visibleAreaTopLocal,
		args.visibleAreaWidth,
		height());
	return args.theme->preparePaintContext(
		_style.get(),
		viewport,
		area,
		args.clip,
		!window()->isActiveWindow());
}

bool MessagesPreviewWrap::listMarkingContentRead() {
	return false;
}

bool MessagesPreviewWrap::listIgnorePaintEvent(QWidget *w, QPaintEvent *e) {
	return false;
}

void MessagesPreviewWrap::listWindowSetInnerFocus() {
	setInnerFocus();
}

bool MessagesPreviewWrap::listAllowsDragForward() {
	return false;
}

bool MessagesPreviewWrap::listThanosEffectEnabled() const {
	return false;
}

void MessagesPreviewBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		MessagesPreviewConfig &&config,
		rpl::producer<QString> title,
		rpl::producer<QString> bottomNotice,
		rpl::producer<QString> emptyText) {
	box->setWidth(st::boxWideWidth);
	box->setTitle(title ? std::move(title) : tr::lng_reply_message_preview());
	box->addButton(tr::lng_box_ok(), [=] { box->closeBox(); });

	if (config.ids.empty()) {
		for (const auto &item : config.ownedItems) {
			item->destroy();
		}
		if (emptyText) {
			Ui::AddDividerText(box->verticalLayout(), std::move(emptyText));
		}
		return;
	}
	const auto preview = box->addRow(
		object_ptr<MessagesPreviewWrap>(box, controller, std::move(config)),
		style::margins());
	box->setFocusCallback([=] {
		preview->setInnerFocus();
	});
	if (bottomNotice) {
		const auto bottom = box->setPinnedToBottomContent(
			object_ptr<Ui::VerticalLayout>(box));
		Ui::AddDividerText(bottom, std::move(bottomNotice));
	}
}

void ReplyMessagePreviewBox(
		not_null<Ui::GenericBox*> box,
		std::shared_ptr<ChatHelpers::Show> show,
		FullMsgId sourceId) {
	const auto controller = show ? show->resolveWindow() : nullptr;
	const auto source = controller
		? controller->session().data().message(sourceId)
		: nullptr;
	const auto reply = source ? source->Get<HistoryMessageReply>() : nullptr;
	if (!reply || reply->hiddenByUser()) {
		box->closeBox();
		return;
	}

	const auto &fields = reply->fields();
	const auto quote = fields.displayQuote();
	if (quote.empty() && !fields.externalMedia) {
		MessagesPreviewBox(
			box,
			controller,
			{},
			tr::lng_reply_message_preview(),
			nullptr,
			tr::lng_reply_message_preview_empty());
		return;
	}

	const auto owner = &source->history()->owner();
	const auto senderPeer = fields.externalSenderId
		? owner->peer(fields.externalSenderId).get()
		: (fields.externalSenderName.isEmpty() && fields.externalPeerId)
		? owner->peer(fields.externalPeerId).get()
		: nullptr;
	const auto hasSender = (senderPeer != nullptr)
		|| !fields.externalSenderName.isEmpty();
	const auto history = owner->history(hasSender
		? controller->session().userPeerId()
		: Data::FakePeerIdForJustName(QString()));

	auto flags = MessageFlags(
		MessageFlag::FakeHistoryItem | MessageFlag::HideDisplayDate);
	if (!fields.externalPostAuthor.isEmpty()) {
		flags |= MessageFlag::HasPostAuthor;
	}
	const auto item = history->makeMessage({
		.id = history->nextNonHistoryEntryId(),
		.flags = flags,
		.date = fields.externalDate,
		.postAuthor = fields.externalPostAuthor,
	}, TextWithEntities(), MTP_messageMediaEmpty());
	item->setQuotedPreviewSender(
		senderPeer,
		fields.externalSenderName,
		fields.externalDate,
		fields.externalPostAuthor);
	if (const auto media = fields.externalMedia.get()) {
		item->setQuotedMediaSource(sourceId);
		if (const auto todolist = media->todolist()) {
			item->overrideMedia(
				std::make_unique<Data::MediaTodoList>(item, todolist));
		} else {
			item->overrideMedia(media->clone(item));
		}
	}
	item->setText(quote);

	auto config = MessagesPreviewConfig{
		.ids = { item->fullId() },
		.ownedItems = { item },
		.context = Context::Replies,
		.usePeerTheme = false,
		.applyCopyRestrictions = false,
		.scrollToBottom = false,
		.onItemViewRefresh = [=](not_null<HistoryItem*> refreshed) {
			if (refreshed->media()
				&& refreshed->media()->storyId()
				&& !quote.empty()
				&& refreshed->originalText().empty()) {
				refreshed->setText(quote);
				refreshed->history()->owner().requestItemTextRefresh(refreshed);
			}
		},
	};
	MessagesPreviewBox(
		box,
		controller,
		std::move(config),
		tr::lng_reply_message_preview(),
		(fields.manualQuote && !quote.empty())
			? tr::lng_reply_message_preview_excerpt()
			: rpl::producer<QString>(),
		nullptr);
}

} // namespace

void ShowMessagesPreview(MessagesPreviewArgs &&args) {
	const auto show = args.show;
	const auto controller = show ? show->resolveWindow() : nullptr;
	if (!controller) {
		return;
	}
	const auto owner = &controller->session().data();
	auto normalized = NormalizePreviewIds(owner, args.ids, args.expandGroups);
	if (normalized.empty() && !args.emptyText) {
		return;
	}
	auto sourceHistory = args.history
		? args.history
		: args.thread
		? args.thread->owningHistory().get()
		: nullptr;
	if (!sourceHistory && !normalized.empty()) {
		const auto first = owner->message(normalized.front());
		const auto candidate = first ? first->history().get() : nullptr;
		if (candidate && ranges::all_of(normalized, [&](FullMsgId id) {
			const auto item = owner->message(id);
			return item && (item->history() == candidate);
		})) {
			sourceHistory = candidate;
		}
	}
	const auto topic = args.thread ? args.thread->asTopic() : nullptr;
	auto config = MessagesPreviewConfig{
		.ids = std::move(normalized),
		.sourceHistory = sourceHistory,
		.topicCreatorId = topic ? topic->creatorId() : PeerId(),
		.topicRootId = args.thread ? args.thread->topicRootId() : MsgId(),
		.monoforumPeerId = args.thread
			? args.thread->monoforumPeerId()
			: PeerId(),
		.context = Context::ChatPreview,
		.usePeerTheme = (sourceHistory != nullptr),
		.applyCopyRestrictions = true,
		.scrollToBottom = args.scrollToBottom,
	};
	show->show(Box(
		MessagesPreviewBox,
		controller,
		std::move(config),
		std::move(args.title),
		std::move(args.bottomNotice),
		std::move(args.emptyText)));
}

void ShowReplyMessagePreview(
		std::shared_ptr<ChatHelpers::Show> show,
		FullMsgId sourceId) {
	show->show(Box(ReplyMessagePreviewBox, show, sourceId));
}

} // namespace HistoryView::Controls
