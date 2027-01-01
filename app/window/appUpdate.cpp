// The window and a newer version of this app (app/update).
#include "app/window/appWindow.h"

#include "app/update/updater.h"

#include <utility>

namespace KytyLink {

void AppWindow::BeginUpdates() {
	auto       keys = KeysHere();
	const auto own  = ReadVersion(KYTYLINK_VERSION);
	if (m_options.hidden || m_own.empty() || keys.empty() || !own) { // a hidden one asks nobody, and one without a folder could not say when it did
		return;
	}
	PretendUpdates(std::make_unique<Updater>(UpdaterSettings {.keys = std::move(keys), .own = *own, .folder = m_own}, MakeFetcher(), FindUpdatePlace(m_own)));
}

void AppWindow::PretendUpdates(std::unique_ptr<Updater> updater) {
	m_updater = std::move(updater);
	if (!m_updater->Begin()) {
		m_updater.reset();
	}
}

void AppWindow::FollowUpdates() {
	const bool wanted = m_data->TakeWantsUpdate();
	if (m_updater == nullptr) {
		return;
	}
	m_updater->Set(m_data->State().settings.looks_for_updates, !m_data->HasTitle());
	wanted ? m_updater->Update() : void();
	m_data->HasUpdate(m_updater->State());
	if (const auto news = m_updater->TakeNews(); !news.empty()) {
		Say("updates: %s", news.c_str());
	}
	if (m_updater->TakeStartsAgain()) {
		Say("starting again");
		m_next = m_updater->Program();
		m_data->Quit();
	}
}

} // namespace KytyLink
