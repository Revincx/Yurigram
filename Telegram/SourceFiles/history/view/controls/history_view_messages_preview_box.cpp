/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/controls/history_view_messages_preview_box.h"

#include "chat_helpers/compose/compose_show.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_forum_topic.h"
#include "data/data_groups.h"
#include "data/data_media_types.h"
#include "data/data_message_reactions.h"
#include "data/data_messages.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "data/data_user.h"
#include "data/data_web_page.h"
#include "dialogs/dialogs_key.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_list_widget.h"
#include "history/view/reactions/history_view_reactions_button.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mainwindow.h"
#include "settings/sections/settings_chat.h"
#include "settings/settings_common.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_theme.h"
#include "ui/effects/animations.h"
#include "ui/image/image_opaque_bounds.h"
#include "ui/layers/generic_box.h"
#include "ui/toast/toast.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/color_editor.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "ui/vertical_list.h"
#include "window/section_widget.h"
#include "window/themes/window_theme.h"
#include "window/window_session_controller.h"

#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_edit_peer_members.h"
#include "styles/style_info.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QBuffer>
#include <QtCore/QMimeData>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtGui/QImageWriter>

#include <array>
#include <cmath>

namespace HistoryView::Controls {
namespace {

constexpr auto kPrefShowSenderName = "messages_preview/show_sender_name";
constexpr auto kPrefShowMemberTag = "messages_preview/show_member_tag";
constexpr auto kPrefShowTimestamp = "messages_preview/show_timestamp";
constexpr auto kPrefShowReply = "messages_preview/show_reply";
constexpr auto kPrefShowReactions = "messages_preview/show_reactions";
constexpr auto kPrefShowWebPage = "messages_preview/show_webpage";
constexpr auto kPrefShowButtons = "messages_preview/show_buttons";
constexpr auto kPrefBackgroundMode = "messages_preview/background_mode";
constexpr auto kPrefSolidColor = "messages_preview/solid_color";
constexpr auto kPrefImageFormat = "messages_preview/image_format";

constexpr auto kCustomColorButtonParts = 7;
constexpr auto kMaxScreenshotSide = 16384;
constexpr auto kMaxScreenshotPixels = qint64(32) * 1024 * 1024;
constexpr auto kJpegQuality = 92;
constexpr auto kWebpQuality = 95;
constexpr auto kAvifQuality = 90;

using SolidPalette = std::array<QColor, kCustomColorButtonParts>;

enum class PreviewBackgroundMode : int {
	Chat = 0,
	Solid = 1,
	Transparent = 2,
};

enum class PreviewImageFormat : int {
	Png = 0,
	Jpeg = 1,
	Webp = 2,
	Avif = 3,
};

struct PreviewDisplayOptions {
	bool showSenderName = true;
	bool showMemberTag = true;
	bool showTimestamp = true;
	bool showReply = true;
	bool showReactions = true;
	bool showWebPage = true;
	bool showButtons = true;
};

struct PreviewBackgroundOptions {
	PreviewBackgroundMode mode = PreviewBackgroundMode::Chat;
	QColor solidColor;
};

struct AvailableDisplayControls {
	bool senderName = false;
	bool memberTag = false;
	bool reply = false;
	bool reactions = false;
	bool webpage = false;
	bool buttons = false;
};

struct MessagesPreviewConfig {
	MessageIdsList ids;
	std::vector<not_null<HistoryItem*>> ownedItems;
	History *sourceHistory = nullptr;
	PeerId topicCreatorId = 0;
	MsgId topicRootId = 0;
	PeerId monoforumPeerId = 0;
	Context context = Context::ChatPreview;
	std::optional<AvailableDisplayControls> displayControls;
	bool usePeerTheme = false;
	bool applyCopyRestrictions = true;
	bool scrollToBottom = false;
	Fn<void(not_null<HistoryItem*>)> onItemViewRefresh;
};

[[nodiscard]] int PreviewTopMargin() {
	return std::max(
		st::msgMargin.bottom(),
		st::historyPaddingBottom + st::msgMargin.bottom() - st::msgMargin.top());
}

[[nodiscard]] const SolidPalette &SolidColorPresets() {
	static const auto kPresets = SolidPalette{
		QColor(0xEE, 0xF1, 0xF5),
		QColor(0xF3, 0xEF, 0xE6),
		QColor(0xD9, 0xE9, 0xF7),
		QColor(0xDC, 0xEC, 0xE1),
		QColor(0xE9, 0xE2, 0xF6),
		QColor(0x24, 0x2F, 0x3D),
		QColor(0x12, 0x16, 0x1C),
	};
	return kPresets;
}

[[nodiscard]] const SolidPalette &CustomButtonColors() {
	static const auto kColors = SolidPalette{
		QColor(0x6C, 0x9C, 0xE8),
		QColor(0xE8, 0x6C, 0x6C),
		QColor(0xF0, 0xA8, 0x54),
		QColor(0xF2, 0xD4, 0x5C),
		QColor(0x63, 0xC4, 0x7A),
		QColor(0x52, 0xB8, 0xD8),
		QColor(0xA6, 0x78, 0xDE),
	};
	return kColors;
}

[[nodiscard]] std::pair<SolidPalette, int> ResolveSolidPalette(
		const QColor &current) {
	auto colors = SolidColorPresets();
	const auto found = ranges::find(colors, current);
	if (found != end(colors)) {
		return { colors, int(found - begin(colors)) };
	}
	colors.back() = current;
	return { colors, int(colors.size()) - 1 };
}

[[nodiscard]] QColor DefaultSolidColor(bool dark) {
	const auto &presets = SolidColorPresets();
	return dark ? presets[5] : presets[0];
}

[[nodiscard]] PreviewDisplayOptions LoadDisplayOptions() {
	auto &settings = Core::App().settings();
	return {
		.showSenderName = settings.readPref<bool>(kPrefShowSenderName, true),
		.showMemberTag = settings.readPref<bool>(kPrefShowMemberTag, true),
		.showTimestamp = settings.readPref<bool>(kPrefShowTimestamp, true),
		.showReply = settings.readPref<bool>(kPrefShowReply, true),
		.showReactions = settings.readPref<bool>(kPrefShowReactions, true),
		.showWebPage = settings.readPref<bool>(kPrefShowWebPage, true),
		.showButtons = settings.readPref<bool>(kPrefShowButtons, true),
	};
}

[[nodiscard]] PreviewBackgroundOptions LoadBackgroundOptions(bool dark) {
	auto &settings = Core::App().settings();
	const auto rawMode = settings.readPref<int>(
		kPrefBackgroundMode,
		int(PreviewBackgroundMode::Chat));
	const auto mode = (rawMode >= int(PreviewBackgroundMode::Chat)
			&& rawMode <= int(PreviewBackgroundMode::Transparent))
		? PreviewBackgroundMode(rawMode)
		: PreviewBackgroundMode::Chat;
	const auto rawColor = settings.readPref<int>(kPrefSolidColor, -1);
	const auto solidColor = (rawColor >= 0 && rawColor <= 0xFFFFFF)
		? QColor::fromRgb(QRgb(0xFF000000u | uint32(rawColor)))
		: DefaultSolidColor(dark);
	return {
		.mode = mode,
		.solidColor = solidColor,
	};
}

void SaveBackgroundMode(PreviewBackgroundMode mode) {
	Core::App().settings().writePref<int>(kPrefBackgroundMode, int(mode));
	Core::App().saveSettingsDelayed();
}

void SaveSolidColor(const QColor &color) {
	Core::App().settings().writePref<int>(
		kPrefSolidColor,
		int(color.rgb() & 0xFFFFFFu));
	Core::App().saveSettingsDelayed();
}

[[nodiscard]] QBrush TransparentPreviewBrush(bool dark) {
	const auto ratio = style::DevicePixelRatio();
	const auto tile = 8 * ratio;
	auto image = QImage(
		2 * tile,
		2 * tile,
		QImage::Format_ARGB32_Premultiplied);
	const auto light = dark
		? QColor(0x28, 0x2E, 0x36)
		: QColor(0xF0, 0xF2, 0xF5);
	const auto shade = dark
		? QColor(0x1F, 0x24, 0x2B)
		: QColor(0xDC, 0xE0, 0xE6);
	image.fill(light);
	{
		auto p = QPainter(&image);
		p.fillRect(0, tile, tile, tile, shade);
		p.fillRect(tile, 0, tile, tile, shade);
	}
	image.setDevicePixelRatio(ratio);
	return QBrush(std::move(image));
}

void PaintCustomColorButton(QPainter &p) {
	const auto &colors = CustomButtonColors();
	p.setPen(Qt::NoPen);

	const auto size = st::settingsAccentColorSize;
	const auto smallSize = size / 8.;
	const auto drawAround = [&](QPointF center, int index) {
		const auto where = QPointF(
			size * (1. + center.x()) / 2.,
			size * (1. + center.y()) / 2.);
		p.setBrush(colors[index]);
		p.drawEllipse(
			where.x() - smallSize,
			where.y() - smallSize,
			2 * smallSize,
			2 * smallSize);
	};
	drawAround(QPointF(), 0);
	for (auto i = 0; i != 6; ++i) {
		const auto angle = i * M_PI / 3.;
		const auto point = QPointF(std::cos(angle), std::sin(angle));
		const auto adjusted = point * (1. - (2 * smallSize / size));
		drawAround(adjusted, i + 1);
	}
}

void PaintTiledPattern(
		QPainter &p,
		const QImage &prepared,
		QSize targetSize,
		int tileHeight,
		int ratio) {
	auto tiled = prepared.scaled(
		tileHeight * ratio,
		tileHeight * ratio,
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation);
	if (tiled.isNull()) {
		return;
	}
	tiled.setDevicePixelRatio(ratio);
	const auto w = tiled.width() / float64(ratio);
	const auto h = tiled.height() / float64(ratio);
	const auto cx = int(std::ceil(targetSize.width() / w));
	const auto cols = ((cx / 2) * 2) + 1;
	const auto rows = int(std::ceil(targetSize.height() / h));
	const auto xshift = (targetSize.width() - cols * w) / 2.;
	for (auto y = 0; y != rows; ++y) {
		for (auto x = 0; x != cols; ++x) {
			p.drawImage(QPointF(xshift + x * w, y * h), tiled);
		}
	}
}

void PaintChatBackgroundForScreenshot(
		QPainter &p,
		not_null<Ui::ChatTheme*> theme,
		QSize targetSize,
		int viewportHeight,
		int ratio) {
	const auto rect = QRect(QPoint(), targetSize);
	const auto &background = theme->background();
	if (background.colorForFill) {
		p.fillRect(rect, *background.colorForFill);
		return;
	}
	const auto &gradient = background.gradientForFill;
	const auto &prepared = background.prepared;
	const auto drawGradient = [&] {
		if (!gradient.isNull()) {
			auto hq = PainterHighQualityEnabler(p);
			p.drawImage(rect, gradient);
		}
	};
	if (background.isPattern) {
		const auto tileHeight = std::max(viewportHeight, targetSize.width());
		if (targetSize.height() <= tileHeight
			&& ratio == style::DevicePixelRatio()) {
			if (const auto request = theme->cacheBackgroundRequest(
					QSize(targetSize.width(), tileHeight))) {
				const auto cached = Ui::CacheBackground(request);
				if (cached.waitingForNegativePattern) {
					p.fillRect(rect, Qt::black);
					return;
				}
				if (!gradient.isNull() && background.patternOpacity < 0.) {
					p.fillRect(rect, Qt::black);
				}
				p.drawImage(QPoint(cached.x, cached.y), cached.image);
				return;
			}
		}
		if (background.waitingForNegativePattern()) {
			p.fillRect(rect, Qt::black);
			return;
		}
		if (!gradient.isNull() && background.patternOpacity < 0.) {
			p.fillRect(rect, Qt::black);
			auto layer = gradient.scaled(
				targetSize * ratio,
				Qt::IgnoreAspectRatio,
				Qt::SmoothTransformation
			).convertToFormat(QImage::Format_ARGB32_Premultiplied);
			layer.setDevicePixelRatio(ratio);
			{
				auto lp = QPainter(&layer);
				if (!prepared.isNull()) {
					lp.setCompositionMode(
						QPainter::CompositionMode_DestinationIn);
					PaintTiledPattern(lp, prepared, targetSize, tileHeight, ratio);
				}
				if (background.patternOpacity > -1.) {
					lp.setCompositionMode(QPainter::CompositionMode_SourceOver);
					lp.setOpacity(1. + background.patternOpacity);
					lp.fillRect(rect, Qt::black);
				}
			}
			p.drawImage(0, 0, layer);
			return;
		}
		drawGradient();
		if (!prepared.isNull()) {
			p.save();
			if (!gradient.isNull()) {
				p.setCompositionMode(QPainter::CompositionMode_SoftLight);
				p.setOpacity(background.patternOpacity);
			}
			PaintTiledPattern(p, prepared, targetSize, tileHeight, ratio);
			p.restore();
		}
		return;
	}
	if (background.tile) {
		drawGradient();
		const auto &tiled = background.preparedForTiled;
		if (!tiled.isNull()) {
			const auto w = tiled.width() / float64(style::DevicePixelRatio());
			const auto h = tiled.height() / float64(style::DevicePixelRatio());
			const auto cols = int(std::ceil(targetSize.width() / w));
			const auto rows = int(std::ceil(targetSize.height() / h));
			for (auto y = 0; y != rows; ++y) {
				for (auto x = 0; x != cols; ++x) {
					p.drawImage(QPointF(x * w, y * h), tiled);
				}
			}
		}
		return;
	}
	if (!prepared.isNull()) {
		const auto fillSize = QSize(
			targetSize.width(),
			std::max(targetSize.height(), viewportHeight));
		auto hq = PainterHighQualityEnabler(p);
		const auto rects = Ui::ComputeChatBackgroundRects(
			fillSize,
			prepared.size());
		p.drawImage(rects.to, prepared, rects.from);
		return;
	}
	if (!gradient.isNull()) {
		drawGradient();
		return;
	}
	p.fillRect(rect, st::windowBg);
}

[[nodiscard]] bool IsImageFormatSupported(PreviewImageFormat format) {
	static const auto kSupported = [] {
		auto set = base::flat_set<QByteArray>();
		for (const auto &entry : QImageWriter::supportedImageFormats()) {
			set.emplace(entry.toLower());
		}
		return set;
	}();
	switch (format) {
	case PreviewImageFormat::Png:
		return true;
	case PreviewImageFormat::Jpeg:
		return kSupported.contains("jpeg") || kSupported.contains("jpg");
	case PreviewImageFormat::Webp:
		return kSupported.contains("webp");
	case PreviewImageFormat::Avif:
		return kSupported.contains("avif");
	}
	Unexpected("Format in IsImageFormatSupported.");
}

[[nodiscard]] QString ImageFormatName(PreviewImageFormat format) {
	switch (format) {
	case PreviewImageFormat::Png: return u"PNG"_q;
	case PreviewImageFormat::Jpeg: return u"JPEG"_q;
	case PreviewImageFormat::Webp: return u"WEBP"_q;
	case PreviewImageFormat::Avif: return u"AVIF"_q;
	}
	Unexpected("Format in ImageFormatName.");
}

[[nodiscard]] QString ImageFormatMime(PreviewImageFormat format) {
	switch (format) {
	case PreviewImageFormat::Png: return u"image/png"_q;
	case PreviewImageFormat::Jpeg: return u"image/jpeg"_q;
	case PreviewImageFormat::Webp: return u"image/webp"_q;
	case PreviewImageFormat::Avif: return u"image/avif"_q;
	}
	Unexpected("Format in ImageFormatMime.");
}

[[nodiscard]] PreviewImageFormat LoadImageFormat(PreviewBackgroundMode mode) {
	const auto raw = Core::App().settings().readPref<int>(
		kPrefImageFormat,
		int(PreviewImageFormat::Png));
	if (raw < int(PreviewImageFormat::Png)
		|| raw > int(PreviewImageFormat::Avif)) {
		return PreviewImageFormat::Png;
	}
	const auto format = PreviewImageFormat(raw);
	if (!IsImageFormatSupported(format)
		|| (mode == PreviewBackgroundMode::Transparent
			&& format == PreviewImageFormat::Jpeg)) {
		return PreviewImageFormat::Png;
	}
	return format;
}

void SaveImageFormat(PreviewImageFormat format) {
	Core::App().settings().writePref<int>(kPrefImageFormat, int(format));
	Core::App().saveSettingsDelayed();
}

[[nodiscard]] bool CopyImageToClipboard(
		QImage image,
		PreviewImageFormat format,
		bool transparent) {
	auto bytes = QByteArray();
	{
		auto buffer = QBuffer(&bytes);
		if (!buffer.open(QIODevice::WriteOnly)) {
			return false;
		}
		auto writer = QImageWriter(&buffer, [&] {
			switch (format) {
			case PreviewImageFormat::Png: return QByteArray("PNG");
			case PreviewImageFormat::Jpeg: return QByteArray("JPEG");
			case PreviewImageFormat::Webp: return QByteArray("WEBP");
			case PreviewImageFormat::Avif: return QByteArray("AVIF");
			}
			Unexpected("Format in CopyImageToClipboard.");
		}());
		auto encoded = QImage();
		switch (format) {
		case PreviewImageFormat::Png:
			encoded = image;
			break;
		case PreviewImageFormat::Jpeg:
			writer.setQuality(kJpegQuality);
			encoded = image.convertToFormat(QImage::Format_RGB32);
			break;
		case PreviewImageFormat::Webp:
			writer.setQuality(kWebpQuality);
			encoded = image.convertToFormat(transparent
				? QImage::Format_ARGB32
				: QImage::Format_RGB32);
			break;
		case PreviewImageFormat::Avif:
			writer.setQuality(kAvifQuality);
			encoded = transparent
				? image
				: image.convertToFormat(QImage::Format_RGB32);
			break;
		}
		if (!writer.write(encoded) || bytes.isEmpty()) {
			return false;
		}
	}
	auto mime = std::make_unique<QMimeData>();
	mime->setData(ImageFormatMime(format), bytes);
	if (format == PreviewImageFormat::Png) {
		mime->setImageData(std::move(image));
	}
	QGuiApplication::clipboard()->setMimeData(mime.release());
	return true;
}

[[nodiscard]] rpl::producer<QString> BackgroundModeLabel(
		PreviewBackgroundMode mode) {
	switch (mode) {
	case PreviewBackgroundMode::Chat:
		return tr::lng_messages_preview_background_chat();
	case PreviewBackgroundMode::Solid:
		return tr::lng_messages_preview_background_solid();
	case PreviewBackgroundMode::Transparent:
		return tr::lng_messages_preview_background_transparent();
	}
	Unexpected("Mode in BackgroundModeLabel.");
}

[[nodiscard]] ElementDisplayOverrides MakeDisplayOverrides(
		const PreviewDisplayOptions &options,
		const AvailableDisplayControls &available) {
	return {
		.showFromName = available.senderName
			? options.showSenderName
			: true,
		.forceShowFromPhoto = true,
		.disableStickyUserpics = true,
		.hideDate = true,
		.hideBottomInfo = !options.showTimestamp,
		.hideReply = !options.showReply,
		.hideReactions = !options.showReactions,
		.hideRightBadge = !options.showMemberTag,
		.hideWebPage = !options.showWebPage,
		.hideInlineKeyboard = !options.showButtons,
		.hideCommentsButton = true,
		.hideRightAction = true,
		.forceIncomingLayout = true,
		.videoPreviewOnly = true,
	};
}

[[nodiscard]] bool ItemHasRightBadge(
		not_null<HistoryItem*> item,
		PeerId topicCreatorId) {
	if (item->boostsApplied() > 0 || item->isDiscussionPost()) {
		return true;
	}
	if (item->author()->isMegagroup()) {
		if (const auto msgsigned = item->Get<HistoryMessageSigned>()) {
			if (!msgsigned->viaBusinessBot && !msgsigned->author.isEmpty()) {
				return true;
			}
		}
	}
	const auto peer = item->history()->peer;
	const auto user = item->author()->asUser();
	if (const auto channel = peer->asMegagroup()) {
		if (user) {
			if (const auto info = channel->mgInfo.get()) {
				const auto userId = peerToUser(user->id);
				if (info->creator == user
					|| info->admins.contains(userId)) {
					return true;
				}
			}
			if (!item->fromRank().isEmpty()) {
				return true;
			}
		}
	} else if (const auto chat = peer->asChat()) {
		if (user) {
			const auto j = chat->memberRanks.find(peerToUser(user->id));
			if (j != chat->memberRanks.end() && !j->second.isEmpty()) {
				return true;
			}
		}
	}
	return topicCreatorId && (item->from()->id == topicCreatorId);
}

[[nodiscard]] AvailableDisplayControls CollectAvailableControls(
		not_null<Data::Session*> owner,
		const MessageIdsList &ids,
		PeerId topicCreatorId,
		MsgId topicRootId) {
	auto result = AvailableDisplayControls();
	auto hasItems = false;
	auto allPrivate = true;
	for (const auto &id : ids) {
		const auto item = owner->message(id);
		if (!item || item->isEmpty()) {
			continue;
		}
		hasItems = true;
		if (!item->history()->peer->isUser()) {
			allPrivate = false;
		}
		if (!result.memberTag && ItemHasRightBadge(item, topicCreatorId)) {
			result.memberTag = true;
		}
		if (!result.reply) {
			if (const auto reply = item->Get<HistoryMessageReply>()) {
				const auto hiddenByTopic = topicRootId
					&& !reply->fields().manualQuote
					&& (reply->messageId() == topicRootId);
				const auto hiddenBySpecial
					= (item->Get<HistoryMessageSuggestion>() != nullptr)
						|| (item->media() && item->media()->giveawayResults());
				if (!reply->hiddenByUser()
					&& !hiddenByTopic
					&& !hiddenBySpecial) {
					result.reply = true;
				}
			}
		}
		if (!result.reactions && !item->reactions().empty()) {
			result.reactions = true;
		}
		if (!result.webpage
			&& !item->hideLinks()
			&& item->computeUnavailableReason().isEmpty()
			&& !item->Has<HistoryMessageLogEntryOriginal>()) {
			if (const auto media = item->media()) {
				if (const auto webpage = media->webpage()) {
					if (!webpage->pendingTill && !webpage->failed) {
						result.webpage = true;
					}
				}
			}
		}
		if (!result.buttons) {
			if (const auto markup = item->inlineReplyMarkup()) {
				if (!markup->data.rows.empty()
					&& !markup->hiddenBy(item->media())
					&& !item->hideInlineKeyboard()) {
					result.buttons = true;
				}
			}
		}
	}
	result.senderName = hasItems && allPrivate;
	return result;
}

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

class SolidColorPalette final : public base::has_weak_ptr {
public:
	SolidColorPalette(
		not_null<Ui::VerticalLayout*> container,
		std::shared_ptr<Ui::Show> show,
		QColor initialColor);

	void setShown(bool shown, anim::type animated);
	[[nodiscard]] rpl::producer<QColor> selected() const;

private:
	class Button final {
	public:
		Button(
			not_null<QWidget*> parent,
			std::optional<QColor> color,
			bool selected);

		void moveToLeft(int x, int y);
		void update(QColor color, bool selected);
		[[nodiscard]] rpl::producer<> clicks() const;
		[[nodiscard]] QColor color() const;

	private:
		void paint();

		Ui::AbstractButton _widget;
		std::optional<QColor> _color;
		Ui::Animations::Simple _selectedAnimation;
		bool _selected = false;

	};

	void applyColor(QColor color);
	void selectCustom();
	void updateInnerGeometry();

	const std::shared_ptr<Ui::Show> _show;
	const not_null<Ui::SlideWrap<>*> _outer;
	std::vector<std::unique_ptr<Button>> _buttons;
	QColor _current;
	rpl::event_stream<QColor> _selected;

};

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
	void setDisplayOptions(const PreviewDisplayOptions &options);
	void setBackgroundOptions(const PreviewBackgroundOptions &options);
	[[nodiscard]] PreviewBackgroundOptions backgroundOptions() const;
	[[nodiscard]] auto backgroundModeChanges() const
		-> rpl::producer<PreviewBackgroundMode>;
	void setImageFormat(PreviewImageFormat format);
	[[nodiscard]] PreviewImageFormat imageFormat() const;
	[[nodiscard]] int measureDesiredWidth(int minWidth, int maxWidth);
	[[nodiscard]] QImage renderScreenshot();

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
		QPainter &p,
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
	const ElementDisplayOverrides &listDisplayOverrides() const override;

	void rebuildOrder(const MessageIdsList &ids);
	void ensureViewerInited();
	void repaintAll();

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

	std::unique_ptr<Ui::ChatTheme> _theme;
	rpl::lifetime _themeLifetime;
	const std::unique_ptr<Ui::ChatStyle> _style;
	const std::optional<AvailableDisplayControls> _availableControls;
	ElementDisplayOverrides _displayOverrides;
	PreviewBackgroundOptions _backgroundOptions;
	rpl::event_stream<PreviewBackgroundMode> _backgroundModeChanges;
	PreviewImageFormat _imageFormat = PreviewImageFormat::Png;
	QBrush _transparentBrush;
	rpl::variable<MessageIdsList> _ids;
	base::flat_map<FullMsgId, int> _order;
	base::flat_set<not_null<HistoryItem*>> _ownedItems;
	base::unique_qptr<ListWidget> _list;
	int _visibleTop = 0;
	int _visibleBottom = 0;
	bool _viewerInited = false;

};

SolidColorPalette::Button::Button(
	not_null<QWidget*> parent,
	std::optional<QColor> color,
	bool selected)
: _widget(parent.get())
, _color(color)
, _selected(selected) {
	_widget.show();
	_widget.setIsListItem(true);
	_widget.resize(st::settingsAccentColorSize, st::settingsAccentColorSize);
	_widget.paintRequest(
	) | rpl::on_next([=] {
		paint();
	}, _widget.lifetime());
}

void SolidColorPalette::Button::moveToLeft(int x, int y) {
	_widget.moveToLeft(x, y);
}

void SolidColorPalette::Button::update(QColor color, bool selected) {
	if (_color != color) {
		_color = color;
		_widget.update();
	}
	if (_selected != selected) {
		_selected = selected;
		_selectedAnimation.start(
			[=] { _widget.update(); },
			_selected ? 0. : 1.,
			_selected ? 1. : 0.,
			st::defaultRadio.duration * 2);
	}
}

rpl::producer<> SolidColorPalette::Button::clicks() const {
	return _widget.clicks() | rpl::to_empty;
}

QColor SolidColorPalette::Button::color() const {
	Expects(_color.has_value());

	return *_color;
}

void SolidColorPalette::Button::paint() {
	auto p = QPainter(&_widget);
	auto hq = PainterHighQualityEnabler(p);

	if (_color) {
		const auto size = st::settingsAccentColorSize;
		Settings::PaintRoundColorButton(
			p,
			size,
			*_color,
			_selectedAnimation.value(_selected ? 1. : 0.));
		p.setOpacity(1.);
		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(QColor(128, 128, 128, 60), st::lineWidth));
		const auto half = st::lineWidth / 2.;
		p.drawEllipse(QRectF(0, 0, size, size).marginsRemoved(
			{ half, half, half, half }));
	} else {
		PaintCustomColorButton(p);
	}
}

SolidColorPalette::SolidColorPalette(
	not_null<Ui::VerticalLayout*> container,
	std::shared_ptr<Ui::Show> show,
	QColor initialColor)
: _show(std::move(show))
, _outer(container->add(
	object_ptr<Ui::SlideWrap<>>(
		container,
		object_ptr<Ui::RpWidget>(container))))
, _current(initialColor) {
	const auto inner = _outer->entity();
	const auto [colors, selected] = ResolveSolidPalette(initialColor);
	_buttons.reserve(colors.size() + 1);
	for (auto i = 0; i != int(colors.size()); ++i) {
		_buttons.push_back(std::make_unique<Button>(
			inner,
			colors[i],
			i == selected));
		_buttons.back()->clicks(
		) | rpl::on_next([=] {
			const auto color = _buttons[i]->color();
			applyColor(color);
			_selected.fire_copy(color);
		}, inner->lifetime());
	}
	_buttons.push_back(std::make_unique<Button>(
		inner,
		std::nullopt,
		false));
	_buttons.back()->clicks(
	) | rpl::on_next([=] {
		selectCustom();
	}, inner->lifetime());

	inner->resize(
		inner->width(),
		st::defaultVerticalListSkip * 2 + st::settingsAccentColorSize);
	inner->widthValue(
	) | rpl::on_next([=] {
		updateInnerGeometry();
	}, inner->lifetime());
}

void SolidColorPalette::setShown(bool shown, anim::type animated) {
	_outer->toggle(shown, animated);
}

rpl::producer<QColor> SolidColorPalette::selected() const {
	return _selected.events();
}

void SolidColorPalette::applyColor(QColor color) {
	_current = color;
	const auto [colors, selected] = ResolveSolidPalette(color);
	for (auto index = 0; index != int(colors.size()); ++index) {
		_buttons[index]->update(colors[index], index == selected);
	}
}

void SolidColorPalette::selectCustom() {
	const auto current = _current;
	_show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		const auto editor = box->addRow(object_ptr<ColorEditor>(
			box,
			ColorEditor::Mode::HSL,
			current));
		const auto save = crl::guard(this, [=] {
			const auto chosen = editor->color();
			applyColor(chosen);
			_selected.fire_copy(chosen);
			box->closeBox();
		});
		editor->submitRequests(
		) | rpl::on_next(save, editor->lifetime());
		box->setFocusCallback([=] {
			editor->setInnerFocus();
		});
		box->addButton(tr::lng_settings_save(), save);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		box->setTitle(tr::lng_messages_preview_background_color_title());
		box->setWidth(editor->width());
	}));
}

void SolidColorPalette::updateInnerGeometry() {
	const auto count = int(_buttons.size());
	const auto inner = _outer->entity();
	const auto size = st::settingsAccentColorSize;
	const auto padding = st::powerSavingButton.padding;
	const auto width = inner->width() - padding.left() - padding.right();
	if (width < size * count) {
		return;
	}
	const auto skip = std::min(
		(width - size * count) / float64(count - 1),
		float64(size));
	const auto y = st::defaultVerticalListSkip;
	auto x = float64(padding.left());
	for (const auto &button : _buttons) {
		button->moveToLeft(int(base::SafeRound(x)), y);
		x += size + skip;
	}
}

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
, _availableControls(config.displayControls)
, _displayOverrides(_availableControls
	? MakeDisplayOverrides(LoadDisplayOptions(), *_availableControls)
	: ElementDisplayOverrides())
, _ids(std::move(config.ids))
, _ownedItems(begin(config.ownedItems), end(config.ownedItems)) {
	rebuildOrder(_ids.current());

	const auto applyTheme = [=](Ui::ChatTheme *source) {
		_themeLifetime.destroy();
		if (!source || source == controller->defaultChatTheme().get()) {
			_theme = Window::Theme::DefaultChatThemeOn(_themeLifetime);
			_style->apply(_theme.get());
		} else {
			_theme = std::make_unique<Ui::ChatTheme>();
			auto background = source->background();
			_theme->setBackground(std::move(background));
			_style->apply(source);
		}
		if (_availableControls) {
			_transparentBrush = TransparentPreviewBrush(_style->dark());
		}
		_theme->repaintBackgroundRequests(
		) | rpl::on_next([=] {
			repaintAll();
		}, _themeLifetime);
		repaintAll();
	};
	if (config.usePeerTheme && _sourceHistory) {
		Window::ChatThemeValueFromPeer(
			controller,
			_sourceHistory->peer
		) | rpl::on_next([=](std::shared_ptr<Ui::ChatTheme> &&theme) {
			applyTheme(theme.get());
		}, lifetime());
	}
	if (!_theme) {
		applyTheme(nullptr);
	}
	if (_availableControls) {
		_backgroundOptions = LoadBackgroundOptions(_style->dark());
		_imageFormat = LoadImageFormat(_backgroundOptions.mode);
		style::PaletteChanged(
		) | rpl::on_next([=] {
			_transparentBrush = TransparentPreviewBrush(_style->dark());
			repaintAll();
		}, lifetime());
	}

	_list = base::make_unique_q<ListWidget>(
		this,
		_session,
		static_cast<ListDelegate*>(this));
	const auto topMargin = PreviewTopMargin();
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
		ensureViewerInited();
		resize(width, topMargin + _list->height());
	}, lifetime());

	_box->setAttribute(Qt::WA_OpaquePaintEvent, false);
	_box->paintRequest() | rpl::on_next([=](QRect clip) {
		const auto geometry = Ui::MapFrom(_box, this, rect());
		const auto fill = geometry.intersected(clip);
		if (!fill.isEmpty()) {
			auto p = QPainter(_box);
			p.setClipRect(fill);
			switch (_backgroundOptions.mode) {
			case PreviewBackgroundMode::Chat:
				Window::SectionWidget::PaintBackground(
					p,
					_theme.get(),
					QSize(_box->width(), _box->window()->height()),
					fill);
				break;
			case PreviewBackgroundMode::Solid:
				p.fillRect(fill, _backgroundOptions.solidColor);
				break;
			case PreviewBackgroundMode::Transparent:
				p.setBrushOrigin(geometry.topLeft());
				p.fillRect(fill, _transparentBrush);
				break;
			}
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

void MessagesPreviewWrap::setDisplayOptions(
		const PreviewDisplayOptions &options) {
	if (!_availableControls) {
		return;
	}
	const auto next = MakeDisplayOverrides(options, *_availableControls);
	if (_displayOverrides == next) {
		return;
	}
	_displayOverrides = next;
	if (_list && _viewerInited) {
		_list->refreshDisplayOverrides();
	}
}

void MessagesPreviewWrap::setBackgroundOptions(
		const PreviewBackgroundOptions &options) {
	const auto modeChanged = (_backgroundOptions.mode != options.mode);
	if (!modeChanged && _backgroundOptions.solidColor == options.solidColor) {
		return;
	}
	_backgroundOptions = options;
	if (modeChanged) {
		_backgroundModeChanges.fire_copy(options.mode);
	}
	repaintAll();
}

PreviewBackgroundOptions MessagesPreviewWrap::backgroundOptions() const {
	return _backgroundOptions;
}

auto MessagesPreviewWrap::backgroundModeChanges() const
-> rpl::producer<PreviewBackgroundMode> {
	return _backgroundModeChanges.events();
}

void MessagesPreviewWrap::setImageFormat(PreviewImageFormat format) {
	_imageFormat = format;
}

PreviewImageFormat MessagesPreviewWrap::imageFormat() const {
	return _imageFormat;
}

int MessagesPreviewWrap::measureDesiredWidth(int minWidth, int maxWidth) {
	if (!_list) {
		return minWidth;
	}
	_list->resizeToWidth(maxWidth, 0);
	ensureViewerInited();
	return std::clamp(_list->preferredContentWidth(), minWidth, maxWidth);
}

QImage MessagesPreviewWrap::renderScreenshot() {
	if (!_list || _list->isEmpty()) {
		return QImage();
	}
	const auto logicalSize = size();
	if (logicalSize.isEmpty()) {
		return QImage();
	}
	const auto fits = [&](int scale) {
		const auto w = qint64(logicalSize.width()) * scale;
		const auto h = qint64(logicalSize.height()) * scale;
		return (w <= kMaxScreenshotSide)
			&& (h <= kMaxScreenshotSide)
			&& (w * h <= kMaxScreenshotPixels);
	};
	auto ratio = style::DevicePixelRatio();
	if (!fits(ratio)) {
		ratio = 1;
		if (!fits(ratio)) {
			return QImage();
		}
	}
	auto messagesLayer = QImage(
		logicalSize * ratio,
		QImage::Format_ARGB32_Premultiplied);
	messagesLayer.setDevicePixelRatio(ratio);
	messagesLayer.fill(Qt::transparent);
	{
		auto p = QPainter(&messagesLayer);
		p.translate(0, _list->y());
		_list->paintSnapshot(p);
	}
	auto croppedSize = logicalSize;
	const auto opaque = Ui::OpaqueBounds(messagesLayer);
	if (!opaque.isEmpty()) {
		const auto leftPx = opaque.left();
		const auto rightPx = opaque.left() + opaque.width();
		const auto maxContentRightPx = (logicalSize.width()
			- (st::msgMargin.right() - st::msgPhotoSkip)) * ratio;
		if (rightPx < maxContentRightPx) {
			const auto croppedWidth = (rightPx + leftPx + ratio - 1) / ratio;
			if (croppedWidth < logicalSize.width()) {
				croppedSize.setWidth(std::max(croppedWidth, 1));
			}
		}
	}
	if (_backgroundOptions.mode == PreviewBackgroundMode::Transparent) {
		if (croppedSize.width() == logicalSize.width()) {
			return messagesLayer;
		}
		auto cropped = messagesLayer.copy(
			0,
			0,
			croppedSize.width() * ratio,
			croppedSize.height() * ratio);
		cropped.setDevicePixelRatio(ratio);
		return cropped;
	}
	auto result = QImage(
		croppedSize * ratio,
		QImage::Format_ARGB32_Premultiplied);
	result.setDevicePixelRatio(ratio);
	if (_backgroundOptions.mode == PreviewBackgroundMode::Solid) {
		result.fill(_backgroundOptions.solidColor);
	} else {
		result.fill(Qt::transparent);
	}
	{
		auto p = QPainter(&result);
		if (_backgroundOptions.mode == PreviewBackgroundMode::Chat) {
			PaintChatBackgroundForScreenshot(
				p,
				_theme.get(),
				croppedSize,
				_box->window()->height(),
				ratio);
		}
		p.drawImage(
			QRect(QPoint(), croppedSize),
			messagesLayer,
			QRect(QPoint(), croppedSize * ratio));
	}
	return result;
}

void MessagesPreviewWrap::rebuildOrder(const MessageIdsList &ids) {
	_order.clear();
	_order.reserve(ids.size());
	for (auto i = 0; i != int(ids.size()); ++i) {
		_order.emplace(ids[i], i);
	}
}

void MessagesPreviewWrap::ensureViewerInited() {
	if (_viewerInited || !_list) {
		return;
	}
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

void MessagesPreviewWrap::repaintAll() {
	update();
	if (_list) {
		_list->update();
	}
	_box->update();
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
	const auto target = (top > 0) ? (top + PreviewTopMargin()) : 0;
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
		QPainter &p,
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

auto MessagesPreviewWrap::listDisplayOverrides() const
-> const ElementDisplayOverrides & {
	return _displayOverrides;
}

not_null<Ui::RippleButton*> AttachRowRipple(
		not_null<Ui::VerticalLayout*> inner,
		not_null<Ui::RpWidget*> content,
		const style::margins &padding) {
	const auto rowButton = Ui::CreateChild<Ui::RippleButton>(
		inner,
		st::defaultRippleAnimation);
	rowButton->stackUnder(content);
	rpl::combine(
		inner->widthValue(),
		content->geometryValue()
	) | rpl::on_next([=](int w, const QRect &r) {
		rowButton->setGeometry(
			0,
			r.y() - padding.top(),
			w,
			r.height() + padding.top() + padding.bottom());
	}, rowButton->lifetime());
	content->setAttribute(Qt::WA_TransparentForMouseEvents);
	return rowButton;
}

not_null<Ui::RpWidget*> AttachExpandArrow(
		not_null<Ui::SettingsButton*> button,
		not_null<Ui::SlideWrap<Ui::VerticalLayout>*> wrap) {
	const auto arrow = Ui::CreateChild<Ui::RpWidget>(button);
	const auto animation = arrow->lifetime().make_state<Ui::Animations::Simple>();
	const auto &arrowIcon = st::permissionsExpandIcon;
	arrow->resize(arrowIcon.size());
	arrow->paintRequest(
	) | rpl::on_next([=, &arrowIcon] {
		auto p = QPainter(arrow);
		const auto center = QPointF(
			arrowIcon.width() / 2.,
			arrowIcon.height() / 2.);
		const auto progress = animation->value(wrap->toggled() ? 1. : 0.);
		auto hq = std::optional<PainterHighQualityEnabler>();
		if (progress > 0.) {
			hq.emplace(p);
			p.translate(center);
			p.rotate(progress * 180.);
			p.translate(-center);
		}
		arrowIcon.paint(p, 0, 0, arrow->width());
	}, arrow->lifetime());

	wrap->toggledValue(
	) | rpl::skip(1) | rpl::on_next([=](bool toggled) {
		animation->start(
			[=] { arrow->update(); },
			toggled ? 0. : 1.,
			toggled ? 1. : 0.,
			st::slideWrapDuration);
	}, button->lifetime());

	button->clicks(
	) | rpl::on_next([=] {
		wrap->toggle(!wrap->toggled(), anim::type::normal);
	}, button->lifetime());

	return arrow;
}

void LayoutExpandHeader(
		not_null<Ui::SettingsButton*> button,
		not_null<Ui::FlatLabel*> label,
		not_null<Ui::FlatLabel*> badge,
		not_null<Ui::RpWidget*> arrow,
		int labelLeft,
		int rightPadding,
		rpl::producer<> extraTrigger) {
	const auto reposition = [=] {
		const auto s = button->size();
		const auto labelRight = s.width() - rightPadding;
		const auto arrowSkip = st::rightsButtonArrowSkip;
		const auto badgeSkip = 2 * badge->st().style.font->bold()->spacew;
		const auto availableWidth = labelRight
			- labelLeft
			- arrow->width()
			- arrowSkip;
		badge->resizeToNaturalWidth(availableWidth);
		label->resizeToWidth(std::max(
			std::min(
				label->textMaxWidth(),
				availableWidth - badgeSkip - badge->width()),
			0));
		label->moveToLeft(
			labelLeft,
			(s.height() - label->height()) / 2);
		const auto badgeLeft = labelLeft + label->width() + badgeSkip;
		badge->moveToLeft(
			badgeLeft,
			(s.height() - badge->height()) / 2);
		arrow->moveToLeft(
			std::min(
				badgeLeft + badge->width() + arrowSkip,
				labelRight - arrow->width()),
			(s.height() - arrow->height()) / 2);
	};
	rpl::merge(
		button->sizeValue() | rpl::to_empty,
		label->naturalWidthValue() | rpl::to_empty,
		std::move(extraTrigger)
	) | rpl::on_next(reposition, button->lifetime());
}

void SetupDisplayControls(
		not_null<Ui::VerticalLayout*> container,
		not_null<MessagesPreviewWrap*> preview,
		const AvailableDisplayControls &available) {
	const auto &st = st::powerSavingButton;

	const auto button = container->add(object_ptr<Ui::SettingsButton>(
		container,
		nullptr,
		st));
	Settings::AddButtonIcon(button, st, { &st::menuIconShowInChat });

	const auto toggleButton = Ui::CreateChild<Ui::SettingsButton>(
		container.get(),
		nullptr,
		st);

	struct State {
		State(const style::Toggle &st, Fn<void()> update)
		: options(LoadDisplayOptions())
		, masterCheck(st, false, std::move(update)) {
		}

		PreviewDisplayOptions options;
		Ui::ToggleView masterCheck;
		rpl::event_stream<> anyChanges;
		std::vector<not_null<Ui::AbstractCheckView*>> innerChecks;
		bool batchUpdating = false;
	};
	const auto state = button->lifetime().make_state<State>(
		st.toggle,
		[=] { toggleButton->update(); });

	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)));
	const auto inner = wrap->entity();
	const auto addOption = [&](
			rpl::producer<TextWithEntities> label,
			bool PreviewDisplayOptions::*member,
			std::string_view prefKey) {
		auto check = std::make_unique<Ui::RoundCheckView>(
			st::defaultCheck,
			state->options.*member);
		const auto checkbox = inner->add(
			object_ptr<Ui::Checkbox>(
				inner,
				std::move(label),
				st::settingsCheckbox,
				std::move(check)),
			st.padding);
		const auto rowButton = AttachRowRipple(inner, checkbox, st.padding);
		const auto checkView = checkbox->checkView();
		rowButton->setClickedCallback([=] {
			checkView->setChecked(
				!checkView->checked(),
				anim::type::normal);
		});
		checkView->checkedChanges(
		) | rpl::on_next([=](bool value) {
			state->options.*member = value;
			Core::App().settings().writePref<bool>(prefKey, value);
			state->anyChanges.fire({});
			if (!state->batchUpdating) {
				Core::App().saveSettingsDelayed();
				preview->setDisplayOptions(state->options);
			}
		}, inner->lifetime());
		state->innerChecks.push_back(checkView);
	};

	if (available.senderName) {
		addOption(
			tr::lng_messages_preview_element_sender_name(tr::marked),
			&PreviewDisplayOptions::showSenderName,
			kPrefShowSenderName);
	}
	if (available.memberTag) {
		addOption(
			tr::lng_messages_preview_element_member_tag(tr::marked),
			&PreviewDisplayOptions::showMemberTag,
			kPrefShowMemberTag);
	}
	addOption(
		tr::lng_messages_preview_element_timestamp(tr::marked),
		&PreviewDisplayOptions::showTimestamp,
		kPrefShowTimestamp);
	if (available.reply) {
		addOption(
			tr::lng_messages_preview_element_reply(tr::marked),
			&PreviewDisplayOptions::showReply,
			kPrefShowReply);
	}
	if (available.reactions) {
		addOption(
			tr::lng_messages_preview_element_reactions(tr::marked),
			&PreviewDisplayOptions::showReactions,
			kPrefShowReactions);
	}
	if (available.webpage) {
		addOption(
			tr::lng_messages_preview_element_webpage(tr::marked),
			&PreviewDisplayOptions::showWebPage,
			kPrefShowWebPage);
	}
	if (available.buttons) {
		addOption(
			tr::lng_messages_preview_element_buttons(tr::marked),
			&PreviewDisplayOptions::showButtons,
			kPrefShowButtons);
	}
	wrap->hide(anim::type::instant);

	const auto countChecked = [=] {
		return int(ranges::count_if(
			state->innerChecks,
			[](const auto &v) { return v->checked(); }));
	};
	const auto separator = Ui::CreateChild<Ui::RpWidget>(container.get());
	separator->paintRequest(
	) | rpl::on_next([=, bg = st.textBgOver] {
		auto p = QPainter(separator);
		p.fillRect(separator->rect(), bg);
	}, separator->lifetime());
	const auto separatorHeight = 2 * st.toggle.border + st.toggle.diameter;
	button->geometryValue(
	) | rpl::on_next([=](const QRect &r) {
		const auto w = st::rightsButtonToggleWidth;
		toggleButton->setGeometry(
			r.x() + r.width() - w,
			r.y(),
			w,
			r.height());
		separator->setGeometry(
			toggleButton->x() - st::lineWidth,
			r.y() + (r.height() - separatorHeight) / 2,
			st::lineWidth,
			separatorHeight);
	}, toggleButton->lifetime());

	const auto checkWidget = Ui::CreateChild<Ui::RpWidget>(toggleButton);
	checkWidget->resize(state->masterCheck.getSize());
	checkWidget->paintRequest(
	) | rpl::on_next([=] {
		auto p = QPainter(checkWidget);
		state->masterCheck.paint(p, 0, 0, checkWidget->width());
	}, checkWidget->lifetime());
	toggleButton->sizeValue(
	) | rpl::on_next([=, toggleSkip = st.toggleSkip](const QSize &s) {
		checkWidget->moveToRight(
			toggleSkip,
			(s.height() - checkWidget->height()) / 2);
	}, toggleButton->lifetime());

	state->anyChanges.events_starting_with(
		rpl::empty_value()
	) | rpl::map(countChecked) | rpl::on_next([=](int count) {
		state->masterCheck.setChecked(count > 0, anim::type::normal);
	}, toggleButton->lifetime());
	state->masterCheck.finishAnimating();

	const auto totalChecks = int(state->innerChecks.size());
	const auto label = Ui::CreateChild<Ui::FlatLabel>(
		button,
		tr::lng_messages_preview_elements_visibility(),
		st::rightsButtonNameLabel);
	label->setAttribute(Qt::WA_TransparentForMouseEvents);
	const auto counter = Ui::CreateChild<Ui::FlatLabel>(
		button,
		state->anyChanges.events_starting_with(
			rpl::empty_value()
		) | rpl::map(countChecked) | rpl::map([=](int checked) {
			return tr::bold(
				QString::number(checked)
					+ '/'
					+ QString::number(totalChecks));
		}));
	counter->setAttribute(Qt::WA_TransparentForMouseEvents);
	const auto arrow = AttachExpandArrow(button, wrap);
	LayoutExpandHeader(
		button,
		label,
		counter,
		arrow,
		st.padding.left(),
		st::rightsButtonToggleWidth,
		state->anyChanges.events_starting_with(rpl::empty_value()));

	toggleButton->clicks(
	) | rpl::on_next([=] {
		const auto next = !state->masterCheck.checked();
		state->batchUpdating = true;
		for (const auto &innerCheck : state->innerChecks) {
			innerCheck->setChecked(next, anim::type::normal);
		}
		state->batchUpdating = false;
		Core::App().saveSettingsDelayed();
		preview->setDisplayOptions(state->options);
	}, button->lifetime());
}

void SetupBackgroundControls(
		not_null<Ui::VerticalLayout*> container,
		std::shared_ptr<Ui::Show> show,
		not_null<MessagesPreviewWrap*> preview) {
	const auto &st = st::powerSavingButton;

	const auto button = container->add(object_ptr<Ui::SettingsButton>(
		container,
		nullptr,
		st));
	Settings::AddButtonIcon(button, st, { &st::menuIconPalette });

	struct State {
		explicit State(PreviewBackgroundOptions initial)
		: options(std::move(initial))
		, mode(options.mode)
		, group(std::make_shared<Ui::RadiobuttonGroup>(int(options.mode))) {
		}

		PreviewBackgroundOptions options;
		rpl::variable<PreviewBackgroundMode> mode;
		std::shared_ptr<Ui::RadiobuttonGroup> group;
		std::unique_ptr<SolidColorPalette> palette;
	};
	const auto state = button->lifetime().make_state<State>(
		preview->backgroundOptions());

	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)));
	const auto inner = wrap->entity();
	const auto addOption = [&](
			PreviewBackgroundMode mode,
			const QString &text) {
		const auto radio = inner->add(
			object_ptr<Ui::Radiobutton>(
				inner,
				state->group,
				int(mode),
				text,
				st::settingsCheckbox),
			st.padding);
		const auto rowButton = AttachRowRipple(inner, radio, st.padding);
		rowButton->setClickedCallback([=] {
			state->group->setValue(int(mode));
		});
	};

	addOption(
		PreviewBackgroundMode::Chat,
		tr::lng_messages_preview_background_chat(tr::now));
	addOption(
		PreviewBackgroundMode::Solid,
		tr::lng_messages_preview_background_solid(tr::now));
	state->palette = std::make_unique<SolidColorPalette>(
		inner,
		std::move(show),
		state->options.solidColor);
	state->palette->setShown(
		state->options.mode == PreviewBackgroundMode::Solid,
		anim::type::instant);
	addOption(
		PreviewBackgroundMode::Transparent,
		tr::lng_messages_preview_background_transparent(tr::now));
	wrap->hide(anim::type::instant);

	state->group->setChangedCallback([=](int value) {
		const auto mode = PreviewBackgroundMode(value);
		state->options.mode = mode;
		state->mode = mode;
		SaveBackgroundMode(mode);
		state->palette->setShown(
			mode == PreviewBackgroundMode::Solid,
			anim::type::normal);
		preview->setBackgroundOptions(state->options);
	});
	state->palette->selected(
	) | rpl::on_next([=](QColor color) {
		state->options.solidColor = color;
		SaveSolidColor(color);
		preview->setBackgroundOptions(state->options);
	}, inner->lifetime());

	const auto label = Ui::CreateChild<Ui::FlatLabel>(
		button,
		tr::lng_messages_preview_background(),
		st::rightsButtonNameLabel);
	label->setAttribute(Qt::WA_TransparentForMouseEvents);
	const auto valueLabel = Ui::CreateChild<Ui::FlatLabel>(
		button,
		state->mode.value() | rpl::map([](PreviewBackgroundMode mode) {
			return BackgroundModeLabel(mode) | rpl::map(tr::bold);
		}) | rpl::flatten_latest());
	valueLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
	const auto arrow = AttachExpandArrow(button, wrap);
	LayoutExpandHeader(
		button,
		label,
		valueLabel,
		arrow,
		st.padding.left(),
		st.padding.right(),
		valueLabel->naturalWidthValue() | rpl::to_empty);
}

void SetupImageFormatControls(
		not_null<Ui::VerticalLayout*> container,
		not_null<MessagesPreviewWrap*> preview) {
	const auto &st = st::powerSavingButton;

	const auto button = container->add(object_ptr<Ui::SettingsButton>(
		container,
		nullptr,
		st));
	Settings::AddButtonIcon(button, st, { &st::menuIconPhoto });

	struct State {
		explicit State(PreviewImageFormat initial)
		: format(initial)
		, group(std::make_shared<Ui::RadiobuttonGroup>(int(initial))) {
		}

		rpl::variable<PreviewImageFormat> format;
		std::shared_ptr<Ui::RadiobuttonGroup> group;
	};
	const auto state = button->lifetime().make_state<State>(
		preview->imageFormat());

	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)));
	const auto inner = wrap->entity();
	const auto addOption = [&](
			not_null<Ui::VerticalLayout*> target,
			PreviewImageFormat format) {
		const auto radio = target->add(
			object_ptr<Ui::Radiobutton>(
				target,
				state->group,
				int(format),
				ImageFormatName(format),
				st::settingsCheckbox),
			st.padding);
		const auto rowButton = AttachRowRipple(target, radio, st.padding);
		rowButton->setClickedCallback([=] {
			state->group->setValue(int(format));
		});
	};

	addOption(inner, PreviewImageFormat::Png);
	auto jpegWrap = (Ui::SlideWrap<Ui::VerticalLayout>*)nullptr;
	if (IsImageFormatSupported(PreviewImageFormat::Jpeg)) {
		jpegWrap = inner->add(
			object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				inner,
				object_ptr<Ui::VerticalLayout>(inner)));
		addOption(jpegWrap->entity(), PreviewImageFormat::Jpeg);
		const auto initialAllowJpeg = (preview->backgroundOptions().mode
			!= PreviewBackgroundMode::Transparent);
		jpegWrap->toggle(initialAllowJpeg, anim::type::instant);
	}
	if (IsImageFormatSupported(PreviewImageFormat::Webp)) {
		addOption(inner, PreviewImageFormat::Webp);
	}
	if (IsImageFormatSupported(PreviewImageFormat::Avif)) {
		addOption(inner, PreviewImageFormat::Avif);
	}
	wrap->hide(anim::type::instant);

	state->group->setChangedCallback([=](int value) {
		const auto format = PreviewImageFormat(value);
		state->format = format;
		SaveImageFormat(format);
		preview->setImageFormat(format);
	});
	if (jpegWrap) {
		preview->backgroundModeChanges(
		) | rpl::on_next([=](PreviewBackgroundMode mode) {
			const auto allowJpeg = (mode != PreviewBackgroundMode::Transparent);
			jpegWrap->toggle(allowJpeg, anim::type::normal);
			if (!allowJpeg
				&& state->format.current() == PreviewImageFormat::Jpeg) {
				state->group->setValue(int(PreviewImageFormat::Png));
			}
		}, inner->lifetime());
	}

	const auto label = Ui::CreateChild<Ui::FlatLabel>(
		button,
		tr::lng_messages_preview_image_format(),
		st::rightsButtonNameLabel);
	label->setAttribute(Qt::WA_TransparentForMouseEvents);
	const auto valueLabel = Ui::CreateChild<Ui::FlatLabel>(
		button,
		state->format.value() | rpl::map([](PreviewImageFormat format) {
			return tr::bold(ImageFormatName(format));
		}));
	valueLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
	const auto arrow = AttachExpandArrow(button, wrap);
	LayoutExpandHeader(
		button,
		label,
		valueLabel,
		arrow,
		st.padding.left(),
		st.padding.right(),
		valueLabel->naturalWidthValue() | rpl::to_empty);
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
	const auto displayControls = config.displayControls;
	const auto preview = box->addRow(
		object_ptr<MessagesPreviewWrap>(box, controller, std::move(config)),
		style::margins());
	const auto maxLimit = st::msgMargin.left()
		+ st::msgPhotoSkip
		+ st::msgMaxWidth
		+ st::msgMargin.right();
	const auto maxWindowWidth = controller->widget()->width()
		- st::boxPadding.left()
		- st::boxPadding.right();
	const auto maxWidth = std::clamp(
		maxLimit,
		st::boxWideWidth,
		std::max(st::boxWideWidth, maxWindowWidth));
	box->setWidth(preview->measureDesiredWidth(st::boxWideWidth, maxWidth));
	box->setFocusCallback([=] {
		preview->setInnerFocus();
	});
	if (displayControls) {
		box->addLeftButton(tr::lng_messages_preview_copy_screenshot(), [=] {
			auto image = preview->renderScreenshot();
			const auto show = box->uiShow();
			if (image.isNull()) {
				show->showToast(
					tr::lng_messages_preview_screenshot_too_large(tr::now));
				return;
			}
			const auto transparent = (preview->backgroundOptions().mode
				== PreviewBackgroundMode::Transparent);
			if (!CopyImageToClipboard(
					std::move(image),
					preview->imageFormat(),
					transparent)) {
				show->showToast(
					tr::lng_messages_preview_screenshot_copy_failed(tr::now));
				return;
			}
			show->showToast({
				.text = {
					tr::lng_messages_preview_screenshot_copied(tr::now),
				},
				.iconLottie = u"toast/copy"_q,
				.iconLottieSize = st::toastLottieIconSize,
			});
		});
	}
	if (displayControls || bottomNotice) {
		const auto bottom = box->setPinnedToBottomContent(
			object_ptr<Ui::VerticalLayout>(box));
		bottom->paintRequest() | rpl::on_next([=](QRect clip) {
			QPainter(bottom).fillRect(clip, st::boxBg);
		}, bottom->lifetime());
		if (displayControls) {
			Ui::AddSkip(bottom, st::settingsPrivacySkipTop);
			SetupDisplayControls(bottom, preview, *displayControls);
			SetupBackgroundControls(bottom, box->uiShow(), preview);
			SetupImageFormatControls(bottom, preview);
			Ui::AddSkip(bottom, st::settingsPrivacySkipTop);
		}
		if (bottomNotice) {
			Ui::AddDividerText(bottom, std::move(bottomNotice));
		}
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
	const auto topicCreatorId = topic ? topic->creatorId() : PeerId();
	const auto topicRootId = args.thread ? args.thread->topicRootId() : MsgId();
	const auto availableControls = CollectAvailableControls(
		owner,
		normalized,
		topicCreatorId,
		topicRootId);
	auto config = MessagesPreviewConfig{
		.ids = std::move(normalized),
		.sourceHistory = sourceHistory,
		.topicCreatorId = topicCreatorId,
		.topicRootId = topicRootId,
		.monoforumPeerId = args.thread
			? args.thread->monoforumPeerId()
			: PeerId(),
		.context = Context::ChatPreview,
		.displayControls = availableControls,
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
