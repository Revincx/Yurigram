/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/controls/history_view_reply_preview_box.h"

#include "chat_helpers/compose/compose_show.h"
#include "core/application.h"
#include "data/data_media_types.h"
#include "data/data_message_reactions.h"
#include "data/data_messages.h"
#include "data/data_session.h"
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

class ReplyPreviewWrap final
	: public Ui::RpWidget
	, private WindowListDelegate {
public:
	ReplyPreviewWrap(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		not_null<History*> history,
		const ReplyFields &fields,
		FullMsgId sourceId,
		PeerData *senderPeer);
	~ReplyPreviewWrap();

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
	bool listInvertedOrder() override;

	void restoreStoryQuoteText();

	const not_null<Ui::GenericBox*> _box;
	const not_null<History*> _history;
	const std::unique_ptr<Ui::ChatTheme> _theme;
	const std::unique_ptr<Ui::ChatStyle> _style;
	TextWithEntities _previewQuote;
	HistoryItem *_item = nullptr;
	base::unique_qptr<ListWidget> _list;
	int _visibleTop = 0;
	int _visibleBottom = 0;
	bool _viewerInited = false;

};

ReplyPreviewWrap::ReplyPreviewWrap(
	not_null<Ui::GenericBox*> box,
	not_null<Window::SessionController*> controller,
	not_null<History*> history,
	const ReplyFields &fields,
	FullMsgId sourceId,
	PeerData *senderPeer)
: RpWidget(box)
, WindowListDelegate(controller)
, _box(box)
, _history(history)
, _theme(Window::Theme::DefaultChatThemeOn(lifetime()))
, _style(std::make_unique<Ui::ChatStyle>(
	history->session().colorIndicesValue()))
, _previewQuote(fields.displayQuote()) {
	_style->apply(_theme.get());

	auto flags = MessageFlags(
		MessageFlag::FakeHistoryItem | MessageFlag::HideDisplayDate);
	if (!fields.externalPostAuthor.isEmpty()) {
		flags |= MessageFlag::HasPostAuthor;
	}
	_item = _history->makeMessage({
		.id = _history->nextNonHistoryEntryId(),
		.flags = flags,
		.date = fields.externalDate,
		.postAuthor = fields.externalPostAuthor,
	}, TextWithEntities(), MTP_messageMediaEmpty());
	_item->setQuotedPreviewSender(
		senderPeer,
		fields.externalSenderName,
		fields.externalDate,
		fields.externalPostAuthor);
	if (const auto media = fields.externalMedia.get()) {
		_item->setQuotedMediaSource(sourceId);
		if (const auto todolist = media->todolist()) {
			_item->overrideMedia(
				std::make_unique<Data::MediaTodoList>(_item, todolist));
		} else {
			_item->overrideMedia(media->clone(_item));
		}
	}
	_item->setText(_previewQuote);

	const auto session = &_history->session();
	_list = base::make_unique_q<ListWidget>(
		this,
		session,
		static_cast<ListDelegate*>(this));
	const auto topMargin = st::msgMargin.bottom();
	_list->move(0, topMargin);
	_list->show();

	session->data().itemViewRefreshRequest(
	) | rpl::on_next([=](not_null<const HistoryItem*> refreshed) {
		if (refreshed == _item) {
			restoreStoryQuoteText();
		}
	}, lifetime());

	session->data().itemRemoved(
	) | rpl::on_next([=](not_null<const HistoryItem*> removed) {
		if (removed == _item) {
			_item = nullptr;
		}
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
			_list->refreshViewer();
			restoreStoryQuoteText();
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

ReplyPreviewWrap::~ReplyPreviewWrap() {
	_list = nullptr;
	if (const auto item = base::take(_item)) {
		item->destroy();
	}
}

void ReplyPreviewWrap::setInnerFocus() {
	if (_list) {
		_list->setFocus();
	}
}

void ReplyPreviewWrap::visibleTopBottomUpdated(int top, int bottom) {
	_visibleTop = top;
	_visibleBottom = bottom;
	if (_list) {
		setChildVisibleTopBottom(_list.get(), top, bottom);
	}
}

void ReplyPreviewWrap::restoreStoryQuoteText() {
	if (!_item
		|| !_list
		|| !_item->media()
		|| !_item->media()->storyId()
		|| _previewQuote.empty()
		|| !_item->originalText().empty()) {
		return;
	}
	_item->setText(_previewQuote);
	_history->owner().requestItemTextRefresh(_item);
}

Context ReplyPreviewWrap::listContext() {
	return Context::Replies;
}

bool ReplyPreviewWrap::listScrollTo(int top, bool syntetic) {
	if (!_list) {
		return false;
	}
	const auto target = (top > 0) ? (top + st::msgMargin.bottom()) : 0;
	if (_visibleTop == target) {
		return false;
	}
	_box->scrollToY(target);
	return true;
}

void ReplyPreviewWrap::listCancelRequest() {
	_box->closeBox();
}

void ReplyPreviewWrap::listDeleteRequest() {
}

void ReplyPreviewWrap::listTryProcessKeyInput(not_null<QKeyEvent*> e) {
}

rpl::producer<Data::MessagesSlice> ReplyPreviewWrap::listSource(
		Data::MessagePosition aroundId,
		int limitBefore,
		int limitAfter) {
	if (!_item) {
		return rpl::single(Data::MessagesSlice{});
	}
	const auto id = _item->fullId();
	return rpl::single(Data::MessagesSlice{
		.ids = { id },
		.nearestToAround = id,
		.skippedBefore = 0,
		.skippedAfter = 0,
		.fullCount = 1,
	});
}

bool ReplyPreviewWrap::listAllowsMultiSelect() {
	return false;
}

bool ReplyPreviewWrap::listIsItemGoodForSelection(not_null<HistoryItem*> item) {
	return false;
}

bool ReplyPreviewWrap::listIsLessInOrder(
		not_null<HistoryItem*> first,
		not_null<HistoryItem*> second) {
	return first->id < second->id;
}

void ReplyPreviewWrap::listSelectionChanged(SelectedItems &&items) {
}

void ReplyPreviewWrap::listMarkReadTill(not_null<HistoryItem*> item) {
}

void ReplyPreviewWrap::listMarkContentsRead(
		const base::flat_set<not_null<HistoryItem*>> &items) {
}

MessagesBarData ReplyPreviewWrap::listMessagesBar(
		const std::vector<not_null<Element*>> &elements,
		bool markLastAsRead) {
	return {};
}

void ReplyPreviewWrap::listContentRefreshed() {
}

void ReplyPreviewWrap::listUpdateDateLink(
		ClickHandlerPtr &link,
		not_null<Element*> view) {
}

bool ReplyPreviewWrap::listElementHideReply(not_null<const Element*> view) {
	return false;
}

bool ReplyPreviewWrap::listElementShownUnread(not_null<const Element*> view) {
	return false;
}

bool ReplyPreviewWrap::listIsGoodForAroundPosition(
		not_null<const Element*> view) {
	return true;
}

void ReplyPreviewWrap::listSendBotCommand(
		const QString &command,
		const FullMsgId &context) {
}

void ReplyPreviewWrap::listSearch(
		const QString &query,
		const FullMsgId &context) {
	const auto controller = listWindow();
	if (controller->openedFolder().current()) {
		controller->closeFolder();
	}
	controller->hideLayer();
	Core::App().hideMediaView();
	controller->searchMessages(query, Dialogs::Key());
}

void ReplyPreviewWrap::listHandleViaClick(not_null<UserData*> bot) {
	listWindow()->showPeerHistory(
		bot->id,
		Window::SectionShow::Way::Forward);
}

not_null<Ui::ChatTheme*> ReplyPreviewWrap::listChatTheme() {
	return _theme.get();
}

CopyRestrictionType ReplyPreviewWrap::listCopyRestrictionType(
		HistoryItem *item) {
	return CopyRestrictionType::None;
}

CopyRestrictionType ReplyPreviewWrap::listCopyMediaRestrictionType(
		not_null<HistoryItem*> item) {
	return CopyRestrictionType::None;
}

CopyRestrictionType ReplyPreviewWrap::listSelectRestrictionType() {
	return CopyRestrictionType::None;
}

auto ReplyPreviewWrap::listAllowedReactionsValue()
-> rpl::producer<Data::AllowedReactions> {
	return rpl::single(Data::AllowedReactions());
}

void ReplyPreviewWrap::listShowPremiumToast(not_null<DocumentData*> document) {
}

void ReplyPreviewWrap::listOpenPhoto(
		not_null<PhotoData*> photo,
		FullMsgId context) {
	listWindow()->openPhoto(photo, { .id = context });
}

void ReplyPreviewWrap::listOpenDocument(
		not_null<DocumentData*> document,
		FullMsgId context,
		bool showInMediaView) {
	listWindow()->openDocument(document, showInMediaView, { .id = context });
}

void ReplyPreviewWrap::listPaintEmpty(
		Painter &p,
		const Ui::ChatPaintContext &context) {
}

QString ReplyPreviewWrap::listElementAuthorRank(not_null<const Element*> view) {
	return {};
}

bool ReplyPreviewWrap::listElementHideTopicButton(
		not_null<const Element*> view) {
	return true;
}

History *ReplyPreviewWrap::listTranslateHistory() {
	return nullptr;
}

void ReplyPreviewWrap::listAddTranslatedItems(
		not_null<TranslateTracker*> tracker) {
}

not_null<QWidget*> ReplyPreviewWrap::listEmojiInteractionsParent() {
	return this;
}

not_null<const Ui::ChatStyle*> ReplyPreviewWrap::listChatStyle() {
	return _style.get();
}

rpl::producer<bool> ReplyPreviewWrap::listChatWideValue() {
	return rpl::single(false);
}

std::unique_ptr<Reactions::Manager> ReplyPreviewWrap::listMakeReactionsManager(
		QWidget *wheelEventsTarget,
		Fn<void(QRect)> update) {
	return nullptr;
}

void ReplyPreviewWrap::listVisibleAreaUpdated() {
}

bool ReplyPreviewWrap::listAnimationsPaused() {
	return !window()->isActiveWindow();
}

Ui::MessageSendingAnimationController *ReplyPreviewWrap::listSendingAnimation() {
	return nullptr;
}

Ui::ChatPaintContext ReplyPreviewWrap::listPreparePaintContext(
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

bool ReplyPreviewWrap::listMarkingContentRead() {
	return false;
}

bool ReplyPreviewWrap::listIgnorePaintEvent(QWidget *w, QPaintEvent *e) {
	return false;
}

void ReplyPreviewWrap::listWindowSetInnerFocus() {
	setInnerFocus();
}

bool ReplyPreviewWrap::listAllowsDragForward() {
	return false;
}

bool ReplyPreviewWrap::listThanosEffectEnabled() const {
	return false;
}

bool ReplyPreviewWrap::listInvertedOrder() {
	return true;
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
	box->setWidth(st::boxWideWidth);
	box->setTitle(tr::lng_reply_message_preview());
	box->addButton(tr::lng_box_ok(), [=] { box->closeBox(); });

	const auto &fields = reply->fields();
	const auto &quote = fields.displayQuote();
	if (quote.empty() && !fields.externalMedia) {
		Ui::AddDividerText(
			box->verticalLayout(),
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
	const auto preview = box->addRow(
		object_ptr<ReplyPreviewWrap>(
			box,
			controller,
			history,
			fields,
			sourceId,
			senderPeer),
		style::margins());
	box->setFocusCallback([=] {
		preview->setInnerFocus();
	});
	if (fields.manualQuote && !quote.empty()) {
		const auto bottom = box->setPinnedToBottomContent(
			object_ptr<Ui::VerticalLayout>(box));
		Ui::AddDividerText(bottom, tr::lng_reply_message_preview_excerpt());
	}
}

} // namespace

void ShowReplyMessagePreview(
		std::shared_ptr<ChatHelpers::Show> show,
		FullMsgId sourceId) {
	show->show(Box(ReplyMessagePreviewBox, show, sourceId));
}

} // namespace HistoryView::Controls
