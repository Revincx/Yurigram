/*
This file is part of 64Gram Desktop,
the unofficial app based on Telegram Desktop.
For license and copyright information please follow this link:
https://github.com/TDesktop-x64/tdesktop/blob/dev/LEGAL
*/
#include <base/timer_rpl.h>
#include <ui/toast/toast.h>
#include <mainwindow.h>
#include <QJsonArray>
#include <QJsonDocument>
#include <QtGui/QGuiApplication>
#include "settings/sections/settings_enhanced.h"

#include "settings/settings_common.h"
#include "settings/settings_builder.h"
#include "settings/sections/settings_chat.h"
#include "settings/sections/settings_main.h"
#include <ui/vertical_list.h>
#include "ui/wrap/vertical_layout.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/popup_menu.h"
#include "ui/text/text_entity.h"
#include "ui/text/text_utilities.h" // Ui::Text::ToUpper
#include "boxes/connection_box.h"
#include "boxes/enhanced_options_box.h"
#include "boxes/link_preview_rules_box.h"
#include "boxes/llm_translate_config_box.h"
#include "lang/translate_provider.h"
#include "lang/translate_llm_settings.h"
#include "ui/layers/generic_box.h"
#include "ui/boxes/single_choice_box.h"
#include "boxes/about_box.h"
#include "ui/boxes/confirm_box.h"
#include "platform/platform_specific.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "lang/lang_keys.h"
#include "lang/lang_instance.h"
#include "core/application.h"
#include "core/chat_enhanced_settings.h"
#include "core/deep_links/deep_links_settings.h"
#include "core/enhanced_settings.h"
#include "core/update_checker.h"
#include "storage/localstorage.h"
#include "data/data_session.h"
#include "data/data_histories.h"
#include "history/history.h"
#include "iv/iv_instance.h"
#include "main/main_session.h"
#include "layout/layout_item_base.h"
#include "facades.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_settings.h"
#include "styles/style_menu_icons.h"
#include "apiwrap.h"
#include "api/api_blocked_peers.h"

namespace Settings {

namespace {

const auto kEnhancedSettingsClipboardPrefix
	= u"yurigram-settings:"_q;

struct DecodeEnhancedSettingsResult {
	bool ok = false;
	QString json;
};

[[nodiscard]] QString EncodeEnhancedSettingsToText(const QString &json) {
	const auto flags = QByteArray::Base64UrlEncoding
		| QByteArray::OmitTrailingEquals;
	return kEnhancedSettingsClipboardPrefix
		+ qs(qCompress(json.toUtf8(), 9).toBase64(flags));
}

[[nodiscard]] DecodeEnhancedSettingsResult DecodeEnhancedSettingsFromText(
		const QString &text) {
	auto result = DecodeEnhancedSettingsResult();
	if (!text.startsWith(kEnhancedSettingsClipboardPrefix)) {
		return result;
	}
	auto encoded = QStringView(text).mid(
		kEnhancedSettingsClipboardPrefix.size()).toLatin1();
	const auto compressed = QByteArray::fromBase64Encoding(
		std::move(encoded),
		QByteArray::Base64UrlEncoding
			| QByteArray::AbortOnBase64DecodingErrors);
	if (!compressed || (*compressed).isEmpty()) {
		return result;
	}
	const auto decoded = qUncompress(*compressed);
	if (decoded.isEmpty()) {
		return result;
	}

	auto error = QJsonParseError();
	const auto parsed = QJsonDocument::fromJson(decoded, &error);
	if (error.error != QJsonParseError::NoError || !parsed.isObject()) {
		return result;
	}
	result.ok = true;
	result.json = QString::fromUtf8(decoded);
	return result;
}

[[nodiscard]] QString StickerHeightLabel(int height) {
	return tr::lng_settings_sticker_height_pixels(
		tr::now,
		lt_height,
		QString::number(height));
}

[[nodiscard]] QString ConfigForTLViewer(const MTPConfig &config) {
	auto buffer = mtpBuffer();
	config.write(buffer);
	const auto bytes = QByteArray(
		reinterpret_cast<const char*>(buffer.constData()),
		buffer.size() * sizeof(mtpPrime));
	return QString::fromLatin1(
		bytes.toBase64(QByteArray::Base64UrlEncoding));
}

[[nodiscard]] not_null<Ui::VerticalLayout*> AddEnhancedGroup(
		not_null<Ui::VerticalLayout*> page,
		rpl::producer<QString> title) {
	AddDivider(page);
	AddSkip(page);
	AddSubsectionTitle(page, std::move(title));
	const auto wrap = page->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			page,
			object_ptr<Ui::VerticalLayout>(page)),
		style::al_justify);
	return wrap->entity();
}

void AddPreviewValue(
		not_null<Ui::SettingsButton*> button,
		rpl::producer<QString> value) {
	const auto &st = button->st();
	const auto height = st.rightLabel.style.font->height;
	auto padding = st.padding;
	padding.setBottom(padding.bottom() + height);
	button->setPaddingOverride(padding);
	const auto label = Ui::CreateChild<Ui::FlatLabel>(
		button.get(),
		st.rightLabel);
	label->setAttribute(Qt::WA_TransparentForMouseEvents);
	label->show();
	rpl::combine(
		button->sizeValue(),
		std::move(value)
	) | rpl::on_next([=, &st](QSize size, const QString &text) {
		label->setText(text);
		const auto width = size.width()
			- st.padding.left()
			- st.padding.right();
		label->resizeToWidth(std::max(width, 1));
		label->moveToLeft(
			st.padding.left(),
			size.height() - padding.bottom());
	}, label->lifetime());
}

[[maybe_unused]] const auto kEnhancedMeta = Builder::BuildHelper({
	.id = Enhanced::Id(),
	.parentId = MainId(),
	.title = &tr::lng_settings_enhanced,
	.icon = &st::menuIconManage,
}, [](Builder::SectionBuilder &builder) {
	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/show-message-id"_q,
			.title = tr::lng_settings_show_message_id(tr::now),
			.keywords = { u"message"_q, u"id"_q, u"info"_q },
			.deeplink = u"tg://settings/enhanced/show-message-id"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/show-message-forward-count"_q,
			.title = tr::lng_settings_show_message_forward_count(tr::now),
			.keywords = {
				u"message"_q,
				u"forward"_q,
				u"shares"_q,
				u"count"_q,
				u"views"_q,
			},
			.deeplink
				= u"tg://settings/enhanced/show-message-forward-count"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/rich-message-blocks-limit"_q,
			.title = tr::lng_settings_rich_message_preview_blocks(tr::now),
			.keywords = {
				u"rich message"_q,
				u"blocks"_q,
				u"preview"_q,
				u"show more"_q,
			},
			.deeplink
				= u"tg://settings/enhanced/rich-message-blocks-limit"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/sticker-height"_q,
			.title = tr::lng_settings_sticker_height(tr::now),
			.keywords = { u"sticker"_q, u"height"_q, u"size"_q },
			.deeplink = u"tg://settings/enhanced/sticker-height"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/show-similar-on-joined"_q,
			.title = tr::lng_settings_show_similar_on_joined(tr::now),
			.keywords = { u"similar"_q, u"recommendations"_q, u"joined"_q },
			.deeplink = u"tg://settings/enhanced/show-similar-on-joined"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/more-right-action-comments"_q,
			.title = tr::lng_settings_more_right_action_comments(tr::now),
			.keywords = { u"context"_q, u"menu"_q, u"comments"_q },
			.deeplink = u"tg://settings/enhanced/more-right-action-comments"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/send-comment-after-forwarding"_q,
			.title = tr::lng_settings_send_comment_after_forwarding(tr::now),
			.keywords = { u"forward"_q, u"comment"_q, u"order"_q },
			.deeplink
				= u"tg://settings/enhanced/send-comment-after-forwarding"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/extra-context-menu-options"_q,
			.title = tr::lng_settings_extra_context_menu_options(tr::now),
			.keywords = {
				u"forward"_q,
				u"repeater"_q,
				u"json"_q,
				u"screenshot"_q,
				u"context"_q,
				u"menu"_q,
			},
			.deeplink = u"tg://settings/enhanced/extra-context-menu-options"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/repeater-reply-to-original"_q,
			.title = tr::lng_settings_repeater_reply_to_orig_msg(tr::now),
			.keywords = { u"repeater"_q, u"reply"_q, u"original"_q },
			.deeplink = u"tg://settings/enhanced/repeater-reply-to-original"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/disable-cloud-draft-sync"_q,
			.title = tr::lng_settings_disable_cloud_draft_sync(tr::now),
			.keywords = { u"draft"_q, u"cloud"_q, u"sync"_q },
			.deeplink = u"tg://settings/enhanced/disable-cloud-draft-sync"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/disable-sync-draft-to-cloud"_q,
			.title = tr::lng_settings_disable_sync_draft_to_cloud(tr::now),
			.keywords = { u"draft"_q, u"cloud"_q, u"sync"_q, u"local"_q },
			.deeplink
				= u"tg://settings/enhanced/disable-sync-draft-to-cloud"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/force-show-webpage-preview"_q,
			.title = tr::lng_settings_force_show_webpage_preview(tr::now),
			.keywords = {
				u"force"_q,
				u"link"_q,
				u"preview"_q,
				u"show"_q,
				u"url"_q,
				u"web page"_q,
				u"webpage"_q,
			},
			.deeplink
				= u"tg://settings/enhanced/force-show-webpage-preview"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/disable-auto-fetch-webpage-preview"_q,
			.title = tr::lng_settings_disable_auto_fetch_webpage_preview(
				tr::now),
			.keywords = {
				u"automatic"_q,
				u"disable"_q,
				u"fetch"_q,
				u"link"_q,
				u"preview"_q,
				u"url"_q,
				u"web page"_q,
				u"webpage"_q,
			},
			.deeplink
				= u"tg://settings/enhanced/disable-auto-fetch-webpage-preview"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/remove-media-spoiler"_q,
			.title = tr::lng_settings_remove_media_spoiler(tr::now),
			.keywords = {
				u"media"_q,
				u"spoiler"_q,
				u"remove"_q,
				u"show"_q,
			},
			.deeplink = u"tg://settings/enhanced/remove-media-spoiler"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/hide-delete-for-others-checkbox"_q,
			.title = tr::lng_settings_hide_delete_for_others_checkbox(tr::now),
			.keywords = {
				u"delete"_q,
				u"private"_q,
				u"chat"_q,
				u"other"_q,
			},
			.deeplink
				= u"tg://settings/enhanced/hide-delete-for-others-checkbox"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/link-preview-replacements"_q,
			.title = tr::lng_link_preview_rules_title(tr::now),
			.keywords = { u"link"_q, u"preview"_q, u"domain"_q, u"regex"_q },
			.deeplink = u"tg://settings/enhanced/link-preview-replacements"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/disable-link-warning"_q,
			.title = tr::lng_settings_disable_link_warning(tr::now),
			.keywords = { u"link"_q, u"warning"_q, u"confirm"_q },
			.deeplink = u"tg://settings/enhanced/disable-link-warning"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/disable-premium-animation"_q,
			.title = tr::lng_settings_disable_premium_animation(tr::now),
			.keywords = { u"premium"_q, u"animation"_q, u"effects"_q },
			.deeplink = u"tg://settings/enhanced/disable-premium-animation"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/disable-global-search"_q,
			.title = tr::lng_settings_disable_global_search(tr::now),
			.keywords = { u"global"_q, u"search"_q, u"server"_q },
			.deeplink = u"tg://settings/enhanced/disable-global-search"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/show-media-metadata"_q,
			.title = tr::lng_settings_show_media_metadata(tr::now),
			.keywords = { u"media"_q, u"metadata"_q, u"codec"_q },
			.deeplink = u"tg://settings/enhanced/show-media-metadata"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/show-gif-media-controls"_q,
			.title = tr::lng_settings_show_gif_media_controls(tr::now),
			.keywords = {
				u"gif"_q,
				u"animation"_q,
				u"media"_q,
				u"playback"_q,
				u"controls"_q,
			},
			.deeplink = u"tg://settings/enhanced/show-gif-media-controls"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/show-group-sender-avatar"_q,
			.title = tr::lng_settings_show_group_sender_avatar(tr::now),
			.keywords = { u"group"_q, u"sender"_q, u"avatar"_q },
			.deeplink = u"tg://settings/enhanced/show-group-sender-avatar"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/show-group-sender-online-status"_q,
			.title = tr::lng_settings_show_group_sender_online_status(tr::now),
			.keywords = {
				u"group"_q,
				u"sender"_q,
				u"avatar"_q,
				u"online"_q,
				u"status"_q,
			},
			.deeplink
				= u"tg://settings/enhanced/show-group-sender-online-status"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/translation-provider"_q,
			.title = tr::lng_translate_provider_setting(tr::now),
			.keywords = { u"translate"_q, u"google"_q, u"crow"_q,
				u"apple"_q, u"provider"_q },
			.deeplink = u"tg://settings/enhanced/translation-provider"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/translate-to-tc"_q,
			.title = tr::lng_settings_translate_to_tc(tr::now),
			.keywords = { u"translate"_q, u"traditional"_q, u"chinese"_q, u"tc"_q },
			.deeplink = u"tg://settings/enhanced/translate-to-tc"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/show-seconds"_q,
			.title = tr::lng_settings_show_seconds(tr::now),
			.keywords = { u"seconds"_q, u"clock"_q, u"time"_q },
			.deeplink = u"tg://settings/enhanced/show-seconds"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/hide-blocked-messages"_q,
			.title = tr::lng_settings_hide_messages(tr::now),
			.keywords = { u"blocked"_q, u"messages"_q, u"spoiler"_q, u"hide"_q },
			.deeplink = u"tg://settings/enhanced/hide-blocked-messages"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/show-emoji-button-as-text"_q,
			.title = tr::lng_settings_show_emoji_button_as_text(tr::now),
			.keywords = { u"emoji"_q, u"button"_q, u"text"_q },
			.deeplink = u"tg://settings/enhanced/show-emoji-button-as-text"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/show-scheduled-button"_q,
			.title = tr::lng_settings_show_scheduled_button(tr::now),
			.keywords = { u"scheduled"_q, u"schedule"_q, u"button"_q },
			.deeplink = u"tg://settings/enhanced/show-scheduled-button"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/radio-controller"_q,
			.title = tr::lng_settings_radio_controller(tr::now),
			.keywords = { u"radio"_q, u"voice"_q, u"controller"_q },
			.deeplink = u"tg://settings/enhanced/radio-controller"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/auto-unmute"_q,
			.title = tr::lng_settings_auto_unmute(tr::now),
			.keywords = { u"auto"_q, u"unmute"_q, u"voice"_q },
			.deeplink = u"tg://settings/enhanced/auto-unmute"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/bitrate-controller"_q,
			.title = tr::lng_bitrate_controller(tr::now),
			.keywords = { u"bitrate"_q, u"audio"_q, u"quality"_q },
			.deeplink = u"tg://settings/enhanced/bitrate-controller"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/enable-hd-video"_q,
			.title = tr::lng_settings_enable_hd_video(tr::now),
			.keywords = { u"hd"_q, u"video"_q, u"quality"_q },
			.deeplink = u"tg://settings/enhanced/enable-hd-video"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/mpris-call-hangup"_q,
			.title = tr::lng_settings_mpris_call_hangup(tr::now),
			.keywords = { u"mpris"_q, u"media"_q, u"hangup"_q },
			.deeplink = u"tg://settings/enhanced/mpris-call-hangup"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/show-peer-id"_q,
			.title = tr::lng_settings_show_peer_id(tr::now),
			.keywords = { u"peer"_q, u"id"_q, u"user"_q, u"chat"_q },
			.deeplink = u"tg://settings/enhanced/show-peer-id"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/show-peer-info"_q,
			.title = tr::lng_settings_show_peer_info(tr::now),
			.keywords = { u"peer"_q, u"info"_q, u"json"_q, u"tlv"_q },
			.deeplink = u"tg://settings/enhanced/show-peer-info"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/hide-all-chats"_q,
			.title = tr::lng_settings_hide_all_chats(tr::now),
			.keywords = { u"hide"_q, u"all"_q, u"chats"_q },
			.deeplink = u"tg://settings/enhanced/hide-all-chats"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/replace-edit-button"_q,
			.title = tr::lng_settings_replace_edit_button(tr::now),
			.keywords = { u"edit"_q, u"button"_q, u"replace"_q },
			.deeplink = u"tg://settings/enhanced/replace-edit-button"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/skip-message"_q,
			.title = tr::lng_settings_skip_message(tr::now),
			.keywords = { u"skip"_q, u"message"_q, u"next"_q },
			.deeplink = u"tg://settings/enhanced/skip-message"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/hide-counter"_q,
			.title = tr::lng_settings_hide_counter(tr::now),
			.keywords = { u"unread"_q, u"counter"_q, u"badge"_q },
			.deeplink = u"tg://settings/enhanced/hide-counter"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/hide-stories"_q,
			.title = tr::lng_settings_hide_stories(tr::now),
			.keywords = { u"stories"_q, u"hide"_q },
			.deeplink = u"tg://settings/enhanced/hide-stories"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/hide-star-ratings"_q,
			.title = tr::lng_settings_hide_star_ratings(tr::now),
			.keywords = { u"stars"_q, u"ratings"_q, u"hide"_q },
			.deeplink = u"tg://settings/enhanced/hide-star-ratings"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/hide-gram-balance"_q,
			.title = tr::lng_settings_hide_gram_balance(tr::now),
			.keywords = {
				u"gram"_q,
				u"balance"_q,
				u"wallet"_q,
				u"profile"_q,
				u"hide"_q,
			},
			.deeplink = u"tg://settings/enhanced/hide-gram-balance"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/force-mobile"_q,
			.title = tr::lng_settings_force_mobile(tr::now),
			.keywords = { u"mobile"_q, u"layout"_q, u"force"_q },
			.deeplink = u"tg://settings/enhanced/force-mobile"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/community-chat-click"_q,
			.title = tr::lng_settings_community_chat_click(tr::now),
			.keywords = {
				u"chat"_q,
				u"community"_q,
				u"avatar"_q,
				u"userpic"_q,
				u"profile"_q,
			},
			.deeplink
				= u"tg://settings/enhanced/community-chat-click"_q,
		};
	});

	builder.add(nullptr, [] {
		return Builder::SearchEntry{
			.id = u"enhanced/show-server-config"_q,
			.title = tr::lng_settings_show_server_config(tr::now),
			.keywords = { u"server"_q, u"config"_q, u"tlv"_q },
			.deeplink = u"tg://settings/enhanced/show-server-config"_q,
		};
	});
});

class EnhancedBuilder final {
public:
	EnhancedBuilder(
		not_null<Window::SessionController*> controller,
		std::vector<std::pair<QString, QPointer<QWidget>>> *highlights,
		QString previewControlId = {});

	void build(not_null<Ui::VerticalLayout*> page);
	[[nodiscard]] PreviewRow buildPreview(
		not_null<Ui::VerticalLayout*> page);

private:
	struct OptionRow {
		not_null<Button*> button;
		not_null<Ui::RpWidget*> previewWidget;
	};

	[[nodiscard]] bool isPreview() const;
	[[nodiscard]] bool matchesControl(const QString &controlId) const;
	void addGroup(
		not_null<Ui::VerticalLayout*> page,
		const tr::phrase<> &title,
		Fn<void(not_null<Ui::VerticalLayout*>)> fill);
	void setupMessages(not_null<Ui::VerticalLayout*> content);
	void setupInterface(not_null<Ui::VerticalLayout*> content);
	void setupBehavior(not_null<Ui::VerticalLayout*> content);
	void setupTranslation(not_null<Ui::VerticalLayout*> content);
	void setupVoiceChat(not_null<Ui::VerticalLayout*> page);
	void setupOther(not_null<Ui::VerticalLayout*> content);
	[[nodiscard]] OptionRow addOptionRow(
		not_null<Ui::VerticalLayout*> content,
		EnhancedSettings::OptionId id,
		std::optional<rpl::producer<QString>> about = std::nullopt);
	void addToggleOption(
		not_null<Ui::VerticalLayout*> content,
		EnhancedSettings::Key<bool> key,
		std::optional<rpl::producer<QString>> about = std::nullopt);
	void addActionOption(
		not_null<Ui::VerticalLayout*> content,
		EnhancedSettings::OptionId id,
		Fn<void()> handler,
		std::optional<rpl::producer<QString>> about = std::nullopt);
	[[nodiscard]] not_null<Button*> addLabeledOption(
		not_null<Ui::VerticalLayout*> content,
		EnhancedSettings::OptionId id,
		rpl::producer<QString> label,
		bool previewValueBelow);
	void addLabeledActionOption(
		not_null<Ui::VerticalLayout*> content,
		EnhancedSettings::OptionId id,
		rpl::producer<QString> label,
		Fn<void()> handler);
	void addIntegerSliderOption(
		not_null<Ui::VerticalLayout*> content,
		EnhancedSettings::Key<int> key,
		Fn<QString(int)> label,
		bool zeroAsMaximum = false);
	void registerControl(
		QString id,
		std::optional<EnhancedSettings::OptionId> option,
		not_null<Ui::RpWidget*> highlightWidget,
		not_null<Ui::RpWidget*> previewWidget,
		Fn<QString()> shareLink = {});

	const not_null<Window::SessionController*> _controller;
	std::vector<std::pair<QString, QPointer<QWidget>>> *_highlights = nullptr;
	const QString _previewControlId;
	QString _currentGroupTitle;
	PreviewRow _previewRow;

};

EnhancedBuilder::EnhancedBuilder(
	not_null<Window::SessionController*> controller,
	std::vector<std::pair<QString, QPointer<QWidget>>> *highlights,
	QString previewControlId)
: _controller(controller)
, _highlights(highlights)
, _previewControlId(std::move(previewControlId)) {
}

bool EnhancedBuilder::isPreview() const {
	return !_previewControlId.isEmpty();
}

bool EnhancedBuilder::matchesControl(const QString &controlId) const {
	return !isPreview() || (_previewControlId == controlId);
}

void EnhancedBuilder::addGroup(
		not_null<Ui::VerticalLayout*> page,
		const tr::phrase<> &title,
		Fn<void(not_null<Ui::VerticalLayout*>)> fill) {
	if (isPreview()) {
		if (_previewRow.widget) {
			return;
		}
		_currentGroupTitle = title(tr::now);
		fill(page);
		return;
	}
	fill(AddEnhancedGroup(page, title()));
}

void EnhancedBuilder::build(not_null<Ui::VerticalLayout*> page) {
	addGroup(page, tr::lng_settings_messages, [=](
			not_null<Ui::VerticalLayout*> content) {
		setupMessages(content);
	});
	addGroup(page, tr::lng_settings_interface, [=](
			not_null<Ui::VerticalLayout*> content) {
		setupInterface(content);
	});
	addGroup(page, tr::lng_settings_behavior, [=](
			not_null<Ui::VerticalLayout*> content) {
		setupBehavior(content);
	});
	addGroup(page, tr::lng_settings_translation, [=](
			not_null<Ui::VerticalLayout*> content) {
		setupTranslation(content);
	});
	setupVoiceChat(page);
	addGroup(page, tr::lng_settings_other, [=](
			not_null<Ui::VerticalLayout*> content) {
		setupOther(content);
	});
}

PreviewRow EnhancedBuilder::buildPreview(
		not_null<Ui::VerticalLayout*> page) {
	build(page);
	if (isPreview()
		&& _previewRow.widget
		&& !_previewRow.widget->isVisibleTo(page)) {
		return {};
	}
	return _previewRow;
}

EnhancedBuilder::OptionRow EnhancedBuilder::addOptionRow(
		not_null<Ui::VerticalLayout*> content,
		EnhancedSettings::OptionId id,
		std::optional<rpl::producer<QString>> about) {
	const auto &descriptor = EnhancedSettings::DescriptorFor(id);
	const auto title = descriptor.title;
	Expects(title != nullptr);
	const auto &buttonStyle = descriptor.restartRequired
		? st::settingsAttentionButton
		: st::settingsButtonNoIcon;
	const auto controlId = EnhancedSettings::ControlId(id);
	if (about) {
		const auto row = content->add(
			object_ptr<Ui::VerticalLayout>(content),
			style::al_justify);
		const auto button = AddButtonWithAbout(
			row,
			(*title)(),
			std::move(*about),
			buttonStyle,
			descriptor.restartRequired
				? st::settingsEnhancedAttentionTitle
				: st::settingsExperimentalTitle);
		registerControl(controlId, id, button, row);
		return { button, row };
	}
	const auto button = AddButtonWithIcon(content, (*title)(), buttonStyle);
	registerControl(controlId, id, button, button);
	return { button, button };
}

void EnhancedBuilder::addToggleOption(
		not_null<Ui::VerticalLayout*> content,
		EnhancedSettings::Key<bool> key,
		std::optional<rpl::producer<QString>> about) {
	if (!matchesControl(EnhancedSettings::ControlId(key.id))) {
		return;
	}
	const auto controller = _controller;
	const auto row = addOptionRow(content, key.id, std::move(about));
	row.button->toggleOn(
		EnhancedSettings::Watch(key)
	)->toggledChanges(
	) | rpl::filter([=](bool value) {
		return value != EnhancedSettings::Get(key);
	}) | rpl::on_next([=](bool value) {
		EnhancedSettings::ApplyOption(controller, key, value);
	}, row.previewWidget->lifetime());
}

void EnhancedBuilder::addActionOption(
		not_null<Ui::VerticalLayout*> content,
		EnhancedSettings::OptionId id,
		Fn<void()> handler,
		std::optional<rpl::producer<QString>> about) {
	if (!matchesControl(EnhancedSettings::ControlId(id))) {
		return;
	}
	addOptionRow(content, id, std::move(about)).button->addClickHandler(
		std::move(handler));
}

not_null<Button*> EnhancedBuilder::addLabeledOption(
		not_null<Ui::VerticalLayout*> content,
		EnhancedSettings::OptionId id,
		rpl::producer<QString> label,
		bool previewValueBelow) {
	const auto &descriptor = EnhancedSettings::DescriptorFor(id);
	const auto title = descriptor.title;
	Expects(title != nullptr);
	const auto &buttonStyle = descriptor.restartRequired
		? st::settingsAttentionButton
		: st::settingsButtonNoIcon;
	if (isPreview() && previewValueBelow) {
		const auto button = AddButtonWithIcon(
			content,
			(*title)(),
			buttonStyle);
		AddPreviewValue(button, std::move(label));
		return button;
	}
	return AddButtonWithLabel(
		content,
		(*title)(),
		std::move(label),
		buttonStyle);
}

void EnhancedBuilder::addLabeledActionOption(
		not_null<Ui::VerticalLayout*> content,
		EnhancedSettings::OptionId id,
		rpl::producer<QString> label,
		Fn<void()> handler) {
	const auto controlId = EnhancedSettings::ControlId(id);
	if (!matchesControl(controlId)) {
		return;
	}
	const auto button = addLabeledOption(
		content,
		id,
		std::move(label),
		true);
	registerControl(controlId, id, button, button);
	button->addClickHandler(std::move(handler));
}

void EnhancedBuilder::addIntegerSliderOption(
		not_null<Ui::VerticalLayout*> content,
		EnhancedSettings::Key<int> key,
		Fn<QString(int)> label,
		bool zeroAsMaximum) {
	const auto controlId = EnhancedSettings::ControlId(key.id);
	if (!matchesControl(controlId)) {
		return;
	}
	const auto constraint = EnhancedSettings::IntegerConstraintFor(key);
	Expects(constraint.minimum < constraint.maximum);
	const auto displayValue = [=] {
		const auto stored = EnhancedSettings::Get(key);
		return (!stored && zeroAsMaximum) ? constraint.maximum : stored;
	};
	const auto row = content->add(
		object_ptr<Ui::VerticalLayout>(content),
		style::al_justify);
	const auto valueLabel = row->lifetime(
	).make_state<rpl::event_stream<QString>>();
	const auto button = addLabeledOption(
		row,
		key.id,
		valueLabel->events_starting_with(label(displayValue())),
		false);
	registerControl(controlId, key.id, button, row);

	const auto slider = row->add(
		object_ptr<Ui::MediaSliderWheelless>(row, st::settingsScale),
		st::settingsBigScalePadding);
	slider->resize(slider->width(), st::settingsScale.seekSize.height());
	slider->setAccessibleName(EnhancedSettings::OptionTitle(key.id));

	const auto controller = _controller;
	const auto fromIndex = [=](int index) {
		return constraint.minimum + index;
	};
	const auto toIndex = [=](int value) {
		return value - constraint.minimum;
	};
	const auto sections = constraint.maximum - constraint.minimum;
	slider->setPseudoDiscrete(
		sections + 1,
		[](int index) { return index; },
		toIndex(displayValue()),
		[=](int index) { valueLabel->fire(label(fromIndex(index))); },
		[=](int index) {
			EnhancedSettings::ApplyOption(
				controller,
				key,
				fromIndex(index));
		});
	EnhancedSettings::Changes(
		key
	) | rpl::on_next([=] {
		const auto value = displayValue();
		slider->setValue(toIndex(value) / float64(sections));
		valueLabel->fire(label(value));
	}, row->lifetime());
}

void EnhancedBuilder::setupMessages(not_null<Ui::VerticalLayout*> content) {
	addToggleOption(content, EnhancedSettings::Option::ShowMessagesId);
	addToggleOption(
		content,
		EnhancedSettings::Option::ShowMessageForwardCount);
	addToggleOption(
		content,
		EnhancedSettings::Option::ForceShowWebPagePreview);
	addToggleOption(
		content,
		EnhancedSettings::Option::DisableAutoFetchWebPagePreview);
	addToggleOption(content, EnhancedSettings::Option::RemoveMediaSpoiler);
	addToggleOption(content, EnhancedSettings::Option::ShowMediaMetadata);
	addToggleOption(content, EnhancedSettings::Option::ShowGifMediaControls);
	addToggleOption(content, EnhancedSettings::Option::HideBlockedMessages);

	const auto blocksKey = EnhancedSettings::Option::RichMessagePreviewBlocksLimit;
	if (matchesControl(EnhancedSettings::ControlId(blocksKey.id))) {
		const auto controller = _controller;
		auto value = rpl::combine(
			tr::lng_font_default(),
			EnhancedSettings::Watch(blocksKey)
		) | rpl::map([](QString defaultLabel, int limit) {
			return limit ? QString::number(limit) : std::move(defaultLabel);
		});
		addLabeledActionOption(
			content,
			blocksKey.id,
			std::move(value),
			[=] { controller->show(Box<RichMessagePreviewBlocksBox>()); });
	}
}

void EnhancedBuilder::setupInterface(not_null<Ui::VerticalLayout*> content) {
	addToggleOption(
		content,
		EnhancedSettings::Option::DisablePremiumAnimation);
	addToggleOption(content, EnhancedSettings::Option::ShowGroupSenderAvatar);
	addToggleOption(
		content,
		EnhancedSettings::Option::ShowGroupSenderOnlineStatus);
	addToggleOption(content, EnhancedSettings::Option::ShowSeconds);

	addIntegerSliderOption(
		content,
		EnhancedSettings::Option::StickerHeight,
		StickerHeightLabel,
		true);
	addIntegerSliderOption(
		content,
		EnhancedSettings::Option::WidgetMaxWidth,
		[](int value) {
			return QString::number(value) + u"%"_q;
		},
		false);

	addToggleOption(
		content,
		EnhancedSettings::Option::ShowEmojiButtonAsText,
		tr::lng_show_emoji_button_as_text_desc());
	addToggleOption(
		content,
		EnhancedSettings::Option::MoreRightActionComments);
	addToggleOption(content, EnhancedSettings::Option::ShowScheduledButton);
	addToggleOption(content, EnhancedSettings::Option::HideAllChats);
	addToggleOption(content, EnhancedSettings::Option::ReplaceEditButton);
	addToggleOption(content, EnhancedSettings::Option::HideCounter);
	addToggleOption(content, EnhancedSettings::Option::HideStories);
	addToggleOption(content, EnhancedSettings::Option::HideStarRatings);
	addToggleOption(content, EnhancedSettings::Option::HideGramBalance);
	addToggleOption(content, EnhancedSettings::Option::ForceMobile);
	addToggleOption(
		content,
		EnhancedSettings::Option::ShowRecentForwardTargets);
	addToggleOption(
		content,
		EnhancedSettings::Option::HideDeleteForOthersCheckbox);
}

void EnhancedBuilder::setupBehavior(not_null<Ui::VerticalLayout*> content) {
	const auto controller = _controller;
	addToggleOption(content, EnhancedSettings::Option::ShowSimilarOnJoined);
	addToggleOption(
		content,
		EnhancedSettings::Option::SendCommentAfterForwarding);
	addToggleOption(
		content,
		EnhancedSettings::Option::DisableCloudDraftSync);
	addToggleOption(
		content,
		EnhancedSettings::Option::DisableSyncDraftToCloud);
	addToggleOption(content, EnhancedSettings::Option::DisableLinkWarning);
	addToggleOption(content, EnhancedSettings::Option::DisableGlobalSearch);
	addActionOption(
		content,
		EnhancedSettings::Option::ExtraContextMenuOptions.id,
		[=] { controller->show(Box<ExtraContextMenuBox>()); });

	const auto repeaterKey = EnhancedSettings::Option::RepeaterReplyToOriginal;
	if (matchesControl(EnhancedSettings::ControlId(repeaterKey.id))) {
		const auto repeaterSubWrap = content->add(
			object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				content,
				object_ptr<Ui::VerticalLayout>(content)),
			style::al_justify);
		addToggleOption(repeaterSubWrap->entity(), repeaterKey);
		repeaterSubWrap->toggleOn(
			EnhancedSettings::Watch(
				EnhancedSettings::Option::ExtraContextMenuOptions
			) | rpl::map([](const QList<int> &options) {
				return options.contains(int(
					EnhancedSettings::ExtraContextMenuOption::Repeater));
			}));
		repeaterSubWrap->finishAnimating();
	}

	addToggleOption(
		content,
		EnhancedSettings::Option::SkipToNext,
		tr::lng_settings_skip_message_desc());
	addToggleOption(content, EnhancedSettings::Option::CommunityChatClick);
	addActionOption(
		content,
		EnhancedSettings::Option::LinkPreviewRules.id,
		[=] { controller->show(Box(LinkPreviewRulesBox)); });
}

void EnhancedBuilder::setupTranslation(not_null<Ui::VerticalLayout*> content) {
	const auto controller = _controller;
	const auto key = EnhancedSettings::Option::TranslateProvider;
	if (matchesControl(EnhancedSettings::ControlId(key.id))) {
		addLabeledActionOption(
			content,
			key.id,
			EnhancedSettings::Watch(key) | rpl::map([](QString id) {
				return Ui::TranslateProviderName(id);
			}),
			[=] {
				const auto providers = std::make_shared<
					std::vector<Ui::TranslateProviderInfo>>(
						Ui::TranslateProviders());
				const auto options = std::make_shared<std::vector<QString>>();
				auto selected = 0;
				for (auto i = 0; i != int(providers->size()); ++i) {
					const auto &provider = (*providers)[i];
					options->push_back(provider.available
						|| provider.id == u"llm"_q
						? provider.name
						: provider.name + u" ("_q
							+ tr::lng_translate_provider_unavailable_short(tr::now)
							+ u")"_q);
					if (provider.id == EnhancedSettings::Get(key)) {
						selected = i;
					}
				}
				controller->show(Box([=](not_null<Ui::GenericBox*> box) {
					SingleChoiceBox(box, {
						.title = tr::lng_translate_provider_setting(),
						.options = *options,
						.initialSelection = selected,
						.callback = [=](int index) {
							const auto &chosen = (*providers)[index];
							if (chosen.selectable) {
								EnhancedSettings::ApplyOption(
									controller,
									key,
									chosen.id);
							} else {
								controller->showToast(
									tr::lng_translate_provider_unavailable(
										tr::now));
							}
						},
					});
				}));
			});
	}

	const auto llmId = u"enhanced/llm-translate"_q;
	if (matchesControl(llmId)) {
		const auto configButton = AddButtonWithIcon(
			content,
			tr::lng_translate_llm_config(),
			st::settingsButtonNoIcon);
		registerControl(
			llmId,
			std::nullopt,
			configButton,
			configButton,
			[=] {
				return Ui::LLMTranslateShareLink(
					&controller->session(),
					Ui::ReadLLMTranslateConfig());
			});
		configButton->addClickHandler([=] {
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				Ui::LLMTranslateConfigBox(box);
			}));
		});
	}

	addToggleOption(
		content,
		EnhancedSettings::Option::LlmTranslateContext,
		tr::lng_translate_llm_context_desc());

	const auto langPackBaseId = Lang::GetInstance().baseId();
	const auto langPackId = Lang::GetInstance().id();
	if (langPackBaseId == u"zh-hant-raw"_q
		|| langPackBaseId == u"zh-hans-raw"_q
		|| langPackBaseId == u"zh-hant"_q
		|| langPackBaseId == u"zh-hans"_q
		|| langPackId == u"zh-hant"_q
		|| langPackId == u"zh-hans"_q) {
		addToggleOption(content, EnhancedSettings::Option::TranslateToTc);
	}
}

void EnhancedBuilder::setupVoiceChat(not_null<Ui::VerticalLayout*> page) {
	if (isPreview() && _previewRow.widget) {
		return;
	}
	const auto controller = _controller;
	_currentGroupTitle = tr::lng_settings_voice_chat(tr::now);
	const auto voiceChatContent = isPreview()
		? page
		: AddEnhancedGroup(page, tr::lng_settings_voice_chat());

	addActionOption(
		voiceChatContent,
		EnhancedSettings::Option::RadioController.id,
		[=] { controller->show(Box<RadioController>()); },
		tr::lng_radio_controller_desc());
	addToggleOption(
		voiceChatContent,
		EnhancedSettings::Option::AutoUnmute,
		tr::lng_auto_unmute_desc());
	addToggleOption(voiceChatContent, EnhancedSettings::Option::HdVideo);

	const auto bitrateKey = EnhancedSettings::Option::Bitrate;
	if (matchesControl(EnhancedSettings::ControlId(bitrateKey.id))) {
		auto bitrateValue = EnhancedSettings::Watch(
			bitrateKey
		) | rpl::map([](int bitrate) {
			return BitrateController::BitrateLabel(bitrate);
		});
		addLabeledActionOption(
			page,
			bitrateKey.id,
			std::move(bitrateValue),
			[=] { controller->show(Box<BitrateController>()); });
	}
	addToggleOption(page, EnhancedSettings::Option::MprisCallHangup);

	if (!isPreview()) {
		AddSkip(page);
	}
}

void EnhancedBuilder::setupOther(not_null<Ui::VerticalLayout*> content) {
	const auto controller = _controller;
	addToggleOption(content, EnhancedSettings::Option::ShowPeerId);

	const auto peerIdType = EnhancedSettings::Option::PeerIdType;
	if (matchesControl(EnhancedSettings::ControlId(peerIdType.id))) {
		const auto peerIdTypeWrap = content->add(
			object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				content,
				object_ptr<Ui::VerticalLayout>(content)),
			style::al_justify);
		addLabeledActionOption(
			peerIdTypeWrap->entity(),
			peerIdType.id,
			EnhancedSettings::Watch(peerIdType) | rpl::map([](int value) {
				return value == int(EnhancedSettings::PeerIdType::MTProto)
					? u"MTProto"_q
					: u"Bot API"_q;
			}),
			[=] {
				static const auto options = std::vector<QString>{
					u"Bot API"_q,
					u"MTProto"_q,
				};
				controller->show(Box([=](not_null<Ui::GenericBox*> box) {
					SingleChoiceBox(box, {
						.title = tr::lng_settings_peer_id_type(),
						.options = options,
						.initialSelection = EnhancedSettings::Get(peerIdType),
						.callback = [=](int index) {
							EnhancedSettings::ApplyOption(
								controller,
								peerIdType,
								index);
						},
					});
				}));
			});
		peerIdTypeWrap->toggleOn(EnhancedSettings::Watch(
			EnhancedSettings::Option::ShowPeerId));
		peerIdTypeWrap->finishAnimating();
	}

	addToggleOption(content, EnhancedSettings::Option::ShowPeerInfo);

	const auto serverConfigId = u"enhanced/show-server-config"_q;
	if (matchesControl(serverConfigId)) {
		const auto showServerConfig = AddButtonWithIcon(
			content,
			tr::lng_settings_show_server_config(),
			st::settingsButtonNoIcon);
		registerControl(
			serverConfigId,
			std::nullopt,
			showServerConfig,
			showServerConfig);
		showServerConfig->addClickHandler([=] {
			controller->session().api().request(
				MTPhelp_GetConfig()
			).done(crl::guard(controller, [=](const MTPConfig &config) {
				Core::App().iv().showTLViewer(
					MTP::details::kCurrentLayer,
					ConfigForTLViewer(config));
			})).fail(crl::guard(controller, [=](const MTP::Error &error) {
				if (!MTP::IgnoreError(error)) {
					controller->showToast(error.type());
				}
			})).send();
		});
	}
}

void EnhancedBuilder::registerControl(
		QString id,
		std::optional<EnhancedSettings::OptionId> option,
		not_null<Ui::RpWidget*> highlightWidget,
		not_null<Ui::RpWidget*> previewWidget,
		Fn<QString()> shareLink) {
	if (isPreview()) {
		if (id == _previewControlId) {
			_previewRow = { previewWidget.get(), _currentGroupTitle };
		}
	} else if (_highlights) {
		_highlights->emplace_back(id, highlightWidget.get());
	}

	const auto shared = std::make_shared<Fn<QString()>>(
		std::move(shareLink));

	const auto prefix = u"enhanced/"_q;
	Expects(id.startsWith(prefix));
	const auto controller = _controller;
	const auto session = &controller->session();
	const auto link = option
		? EnhancedSettings::DeepLink(session, *option)
		: session->createInternalLinkFull(
			u"%1/"_q.arg(
				Core::DeepLinks::kSettingsRouteChannel.utf16())
				+ id.mid(prefix.size()));
	const auto menu = highlightWidget->lifetime(
	).make_state<base::unique_qptr<Ui::PopupMenu>>();
	highlightWidget->events(
	) | rpl::filter([](not_null<QEvent*> e) {
		return e->type() == QEvent::ContextMenu;
	}) | rpl::on_next([=](not_null<QEvent*> e) {
		*menu = base::make_unique_q<Ui::PopupMenu>(
			highlightWidget,
			st::popupMenuWithIcons);
		const auto copy = [=](QString value) {
			TextUtilities::SetClipboardText({ std::move(value) });
			controller->showToast({
				.text = { tr::lng_username_copied(tr::now) },
				.iconLottie = u"toast/voip_invite"_q,
				.iconLottieSize = st::toastLottieIconSize,
			});
		};
		(*menu)->addAction(
			tr::lng_auction_menu_copy_link(tr::now),
			[=] { copy(link); },
			&st::menuIconCopy);
		const auto sharedLink = (!option && *shared)
			? (*shared)()
			: QString();
		if (option || !sharedLink.isEmpty()) {
			(*menu)->addAction(
				tr::lng_settings_share_current_setting(tr::now),
				[=] {
					copy(option
						? EnhancedSettings::DeepLinkWithCurrentValue(
							session, *option)
						: sharedLink);
				},
				&st::menuIconCopy);
		}
		(*menu)->popup(QCursor::pos());
		e->accept();
	}, highlightWidget->lifetime());
}

} // namespace

	Type EnhancedId() {
		return Enhanced::Id();
	}

	PreviewRow Enhanced::BuildPreview(
			not_null<Ui::VerticalLayout*> container,
			not_null<Window::SessionController*> controller,
			const QString &controlId) {
		const auto prefix = u"enhanced/"_q;
		if (!controlId.startsWith(prefix)
			|| controlId.size() == prefix.size()) {
			return {};
		}
		auto builder = EnhancedBuilder(controller, nullptr, controlId);
		return builder.buildPreview(container);
	}

	rpl::producer<QString> Enhanced::title() {
		return tr::lng_settings_enhanced();
	}

	void Enhanced::fillTopBarMenu(
			const Ui::Menu::MenuCallback &addAction) {
		const auto window = &controller()->window();
		addAction(
			tr::lng_export_start(tr::now),
			[=] {
				TextUtilities::SetClipboardText({
					EncodeEnhancedSettingsToText(
						EnhancedSettings::Serialize()),
				});
				window->showToast({
					.text = {
						tr::lng_settings_enhanced_export_done(tr::now),
					},
					.iconLottie = u"toast/copy"_q,
					.iconLottieSize = st::toastLottieIconSize,
				});
			},
			&st::menuIconCopy);
		if (!DecodeEnhancedSettingsFromText(
				QGuiApplication::clipboard()->text()).ok) {
			return;
		}
		addAction(
			tr::lng_settings_enhanced_import(tr::now),
			[=] {
				const auto decoded = DecodeEnhancedSettingsFromText(
					QGuiApplication::clipboard()->text());
				if (!decoded.ok) {
					window->showToast(
						tr::lng_settings_enhanced_import_invalid(tr::now));
					return;
				}
				if (!EnhancedSettings::Deserialize(decoded.json)) {
					window->showToast(
						tr::lng_settings_enhanced_import_unsupported(
							tr::now));
					return;
				}
				window->showToast({
					.text = { tr::lng_settings_enhanced_import_done(tr::now) },
					.iconLottie = u"toast/save_to_gallery"_q,
					.iconLottieSize = st::toastLottieIconSize,
				});
			},
			&st::menuIconImportTheme);
	}

	Enhanced::Enhanced(
			QWidget *parent,
			not_null<Window::SessionController *> controller)
			: Section(parent, controller) {
		setupContent();
	}

	void Enhanced::setupContent() {
		const auto page = Ui::CreateChild<Ui::VerticalLayout>(this);
		EnhancedBuilder(controller(), &_highlightControls).build(page);
		Ui::ResizeFitChild(this, page);
	}

	void Enhanced::showFinished() {
		for (const auto &[id, widget] : _highlightControls) {
			if (widget) {
				controller()->checkHighlightControl(id, widget);
			}
		}
		Section<Enhanced>::showFinished();
	}
} // namespace Settings
