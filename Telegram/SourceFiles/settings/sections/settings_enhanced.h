/*
This file is part of 64Gram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/TDesktop-x64/tdesktop/blob/dev/LEGAL
*/
#pragma once

#include "settings/settings_common_session.h"
#include "settings/settings_type.h"

#include <QPointer>

#include <vector>

namespace Window {
class SessionController;
} // namespace Window

namespace Settings {

	[[nodiscard]] Type EnhancedId();

	class Enhanced : public Section<Enhanced> {
	public:
		Enhanced(
				QWidget *parent,
				not_null<Window::SessionController *> controller);
		[[nodiscard]] static PreviewRow BuildPreview(
			not_null<Ui::VerticalLayout*> container,
			not_null<Window::SessionController*> controller,
			const QString &controlId);
		[[nodiscard]] rpl::producer<QString> title() override;
		void fillTopBarMenu(
			const Ui::Menu::MenuCallback &addAction) override;
		void showFinished() override;

	private:
		void setupContent();

		std::vector<std::pair<QString, QPointer<QWidget>>> _highlightControls;

	};

} // namespace Settings
