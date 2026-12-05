/******************************************************************************
    Copyright (C) 2025 by the OBS Project

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
******************************************************************************/

#include "AudioPlaylistPlayer.hpp"

#include <OBSApp.hpp>
#include <obs-module.h>
#include <qt-wrappers.hpp>

#include <algorithm>
#include <QComboBox>
#include <QColor>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QSignalBlocker>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSlider>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

void OBSMediaEnded(void *data, calldata_t *)
{
	auto *player = static_cast<AudioPlaylistPlayer *>(data);
	QMetaObject::invokeMethod(player, "HandleMediaEnded", Qt::QueuedConnection);
}

}

AudioPlaylistPlayer::AudioPlaylistPlayer(QWidget *parent) : QWidget(parent)
{
	auto *layout = new QHBoxLayout(this);
	auto *playerWidget = new QWidget(this);
	auto *playerLayout = new QVBoxLayout(playerWidget);
	auto *selectLayout = new QHBoxLayout();
	auto *fileButton = new QPushButton(QTStr("MusicPlayer.ChooseFile"), playerWidget);
	auto *folderButton = new QPushButton(QTStr("MusicPlayer.ChooseFolder"), playerWidget);
	playlistButton = new QPushButton(QTStr("MusicPlayer.ShowPlaylist"), playerWidget);
	playlistSelector = new QComboBox(playerWidget);
	createPlaylistButton = new QPushButton(QTStr("MusicPlayer.Playlist.Create"), playerWidget);
	renamePlaylistButton = new QPushButton(QTStr("MusicPlayer.Playlist.Rename"), playerWidget);

	selectLayout->addWidget(fileButton);
	selectLayout->addWidget(folderButton);
	selectLayout->addWidget(playlistButton);
	playerLayout->addLayout(selectLayout);

	auto *playlistSelectLayout = new QHBoxLayout();
	playlistSelectLayout->addWidget(playlistSelector, 1);
	playlistSelectLayout->addWidget(createPlaylistButton);
	playlistSelectLayout->addWidget(renamePlaylistButton);
	playerLayout->addLayout(playlistSelectLayout);

	trackLabel = new QLabel(QTStr("MusicPlayer.NoTrack"), playerWidget);
	trackLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	trackLabel->setMinimumWidth(220);
	playerLayout->addWidget(trackLabel);

	auto *progressLayout = new QHBoxLayout();
	positionLabel = new QLabel(QStringLiteral("00:00"), playerWidget);
	durationLabel = new QLabel(QStringLiteral("00:00"), playerWidget);
	progressSlider = new QSlider(Qt::Horizontal, playerWidget);
	progressSlider->setRange(0, 1000);
	progressSlider->setEnabled(false);
	progressLayout->addWidget(positionLabel);
	progressLayout->addWidget(progressSlider, 1);
	progressLayout->addWidget(durationLabel);
	playerLayout->addLayout(progressLayout);

	auto *controlsLayout = new QHBoxLayout();
	previousButton = new QPushButton(playerWidget);
	previousButton->setIcon(QIcon(QStringLiteral(":/res/images/media/media_previous.svg")));
	previousButton->setToolTip(QTStr("MusicPlayer.PreviousTrack"));
	playPauseButton = new QPushButton(playerWidget);
	nextButton = new QPushButton(playerWidget);
	nextButton->setIcon(QIcon(QStringLiteral(":/res/images/media/media_next.svg")));
	nextButton->setToolTip(QTStr("MusicPlayer.NextTrack"));
	controlsLayout->addStretch();
	controlsLayout->addWidget(previousButton);
	controlsLayout->addWidget(playPauseButton);
	controlsLayout->addWidget(nextButton);
	controlsLayout->addStretch();
	playerLayout->addLayout(controlsLayout);
	playerLayout->addStretch();
	layout->addWidget(playerWidget);

	playlistPanel = new QWidget(this);
	auto *playlistLayout = new QVBoxLayout(playlistPanel);
	playlistWidget = new QTreeWidget(playlistPanel);
	playlistWidget->setColumnCount(2);
	playlistWidget->setHeaderLabels({QTStr("MusicPlayer.Playlist.Track"), QTStr("MusicPlayer.Playlist.Status")});
	playlistWidget->setRootIsDecorated(false);
	playlistWidget->setUniformRowHeights(true);
	playlistWidget->setMinimumWidth(240);
	playlistWidget->header()->setStretchLastSection(false);
	playlistWidget->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	playlistWidget->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	removeTrackButton = new QPushButton(QTStr("MusicPlayer.Playlist.RemoveTrack"), playlistPanel);
	playlistLayout->addWidget(removeTrackButton, 0, Qt::AlignRight);
	playlistLayout->addWidget(playlistWidget);
	playlistPanel->setVisible(false);
	layout->addWidget(playlistPanel, 1);

	progressTimer = new QTimer(this);
	progressTimer->setInterval(250);

	connect(fileButton, &QPushButton::clicked, this, &AudioPlaylistPlayer::ChooseFile);
	connect(folderButton, &QPushButton::clicked, this, &AudioPlaylistPlayer::ChooseFolder);
	connect(playlistButton, &QPushButton::clicked, this, &AudioPlaylistPlayer::TogglePlaylist);
	connect(createPlaylistButton, &QPushButton::clicked, this, &AudioPlaylistPlayer::CreatePlaylist);
	connect(renamePlaylistButton, &QPushButton::clicked, this, &AudioPlaylistPlayer::RenamePlaylist);
	connect(playlistSelector, &QComboBox::currentIndexChanged, this, &AudioPlaylistPlayer::SelectPlaylist);
	connect(removeTrackButton, &QPushButton::clicked, this, &AudioPlaylistPlayer::RemoveSelectedTrack);
	connect(previousButton, &QPushButton::clicked, this, &AudioPlaylistPlayer::PlayPreviousTrack);
	connect(nextButton, &QPushButton::clicked, this, &AudioPlaylistPlayer::PlayNextTrack);
	connect(playPauseButton, &QPushButton::clicked, this, &AudioPlaylistPlayer::TogglePlayback);
	connect(playlistWidget, &QTreeWidget::itemDoubleClicked, this,
		[this](QTreeWidgetItem *, int) { PlaySelectedTrack(); });
	connect(playlistWidget, &QTreeWidget::currentItemChanged, this,
		[this](QTreeWidgetItem *item, QTreeWidgetItem *) { removeTrackButton->setEnabled(item != nullptr); });
	connect(progressSlider, &QSlider::sliderReleased, this, &AudioPlaylistPlayer::SeekToPosition);
	connect(progressTimer, &QTimer::timeout, this, &AudioPlaylistPlayer::UpdateProgress);

	LoadPlaylists();
	RefreshPlaylistSelector();
	RefreshPlaylist();
	UpdatePlaybackButton();
	progressTimer->start();
}

AudioPlaylistPlayer::~AudioPlaylistPlayer()
{
	progressTimer->stop();
	mediaEndedSignal.Disconnect();

	if (source && sourceActive) {
		obs_source_dec_active(source);
		sourceActive = false;
	}
}

void AudioPlaylistPlayer::ChooseFile()
{
	const QStringList paths = QFileDialog::getOpenFileNames(this, QTStr("MusicPlayer.ChooseFile"), QString(),
								QTStr("MusicPlayer.MP3Files"));
	if (paths.isEmpty())
		return;

	AddTracks(paths);
}

void AudioPlaylistPlayer::ChooseFolder()
{
	const QString folder = QFileDialog::getExistingDirectory(this, QTStr("MusicPlayer.ChooseFolder"));
	if (folder.isEmpty())
		return;

	const QFileInfoList files = QDir(folder).entryInfoList({QStringLiteral("*.mp3"), QStringLiteral("*.MP3")},
							      QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
	QStringList newTracks;
	newTracks.reserve(files.size());
	for (const QFileInfo &file : files)
		newTracks.push_back(file.absoluteFilePath());

	AddTracks(newTracks);
}

void AudioPlaylistPlayer::AddTracks(const QStringList &newTracks)
{
	if (currentPlaylist < 0 || currentPlaylist >= playlists.size())
		return;

	if (newTracks.isEmpty()) {
		if (playlists.at(currentPlaylist).tracks.isEmpty())
			trackLabel->setText(QTStr("MusicPlayer.NoMp3Files"));
		return;
	}

	Playlist &playlist = playlists[currentPlaylist];
	playlist.tracks.append(newTracks);
	SavePlaylists();
	RefreshPlaylist();

	if (playbackTrack < 0) {
		const int nextTrack = NextUnplayedTrack(currentPlaylist);
		if (nextTrack >= 0)
			PlayTrack(currentPlaylist, nextTrack);
	}

	UpdatePlaybackButton();
}

void AudioPlaylistPlayer::PlayTrack(int playlistIndex, int index)
{
	if (playlistIndex < 0 || playlistIndex >= playlists.size())
		return;

	Playlist &playlist = playlists[playlistIndex];
	if (index < 0 || index >= playlist.tracks.size())
		return;

	if (playbackPlaylist >= 0 && playbackPlaylist < playlists.size() && playbackTrack >= 0 &&
	    (playbackPlaylist != playlistIndex || playbackTrack != index)) {
		playlists[playbackPlaylist].playedTracks.insert(playbackTrack);
		SavePlaylists();
	}

	playbackPlaylist = playlistIndex;
	playbackTrack = index;
	PlayCurrentTrack();
}

void AudioPlaylistPlayer::PlayCurrentTrack()
{
	if (playbackPlaylist < 0 || playbackPlaylist >= playlists.size())
		return;

	const Playlist &playlist = playlists.at(playbackPlaylist);
	if (playbackTrack < 0 || playbackTrack >= playlist.tracks.size())
		return;

	OBSDataAutoRelease settings = obs_data_create();
	obs_data_set_bool(settings, "is_local_file", true);
	obs_data_set_string(settings, "local_file", QT_TO_UTF8(playlist.tracks.at(playbackTrack)));
	obs_data_set_bool(settings, "looping", false);
	obs_data_set_bool(settings, "restart_on_activate", false);
	obs_data_set_bool(settings, "close_when_inactive", false);
	obs_data_set_bool(settings, "clear_on_media_end", true);

	if (!source) {
		source = obs_source_create_private("ffmpeg_source", "Background Music Player", settings);
		if (!source) {
			blog(LOG_ERROR, "Unable to create the background music player source");
			trackLabel->setText(QTStr("MusicPlayer.SourceUnavailable"));
			RefreshPlaylist();
			UpdatePlaybackButton();
			return;
		}

		mediaEndedSignal.Connect(obs_source_get_signal_handler(source), "media_ended", OBSMediaEnded, this);
		obs_source_set_monitoring_enabled(source, true);
		obs_source_inc_active(source);
		sourceActive = true;
	} else {
		obs_source_update(source, settings);
	}

	trackLabel->setToolTip(playlist.tracks.at(playbackTrack));
	UpdateTrackLabel();
	RefreshPlaylist();
	UpdatePlaybackButton();
	UpdateProgress();
}

void AudioPlaylistPlayer::PlayPreviousTrack()
{
	const int playlistIndex = playbackPlaylist >= 0 && playbackPlaylist < playlists.size() ? playbackPlaylist
											     : currentPlaylist;
	if (playlistIndex < 0 || playlistIndex >= playlists.size())
		return;

	const Playlist &playlist = playlists.at(playlistIndex);
	if (playlist.tracks.isEmpty())
		return;

	if (playbackPlaylist == playlistIndex && playbackTrack > 0) {
		PlayTrack(playlistIndex, playbackTrack - 1);
	} else if (playbackPlaylist == playlistIndex && playbackTrack == 0) {
		if (source)
			obs_source_media_restart(source);
	} else {
		for (int index = playlist.tracks.size() - 1; index >= 0; --index) {
			if (playlist.playedTracks.contains(index)) {
				PlayTrack(playlistIndex, index);
				return;
			}
		}
	}
}

void AudioPlaylistPlayer::PlayNextTrack()
{
	const int playlistIndex = playbackTrack >= 0 && playbackPlaylist >= 0 && playbackPlaylist < playlists.size()
					  ? playbackPlaylist
					  : currentPlaylist;
	PlayNextTrackInPlaylist(playlistIndex);
}

void AudioPlaylistPlayer::PlayNextTrackInPlaylist(int playlistIndex)
{
	if (playlistIndex < 0 || playlistIndex >= playlists.size())
		return;

	if (playbackPlaylist == playlistIndex && playbackTrack >= 0) {
		playlists[playlistIndex].playedTracks.insert(playbackTrack);
		SavePlaylists();
	}

	const int nextTrack = NextUnplayedTrack(playlistIndex);
	if (nextTrack >= 0) {
		PlayTrack(playlistIndex, nextTrack);
		return;
	}

	playbackTrack = -1;
	if (source)
		obs_source_media_stop(source);
	trackLabel->setText(QTStr("MusicPlayer.NoTrack"));
	ResetProgress();
	RefreshPlaylist();
	UpdatePlaybackButton();
}

void AudioPlaylistPlayer::TogglePlayback()
{
	if (playbackTrack < 0) {
		int playlistIndex = playbackPlaylist >= 0 && playbackPlaylist < playlists.size() ? playbackPlaylist
												 : currentPlaylist;
		int nextTrack = NextUnplayedTrack(playlistIndex);
		if (nextTrack < 0 && currentPlaylist != playlistIndex) {
			playlistIndex = currentPlaylist;
			nextTrack = NextUnplayedTrack(playlistIndex);
		}
		if (nextTrack >= 0)
			PlayTrack(playlistIndex, nextTrack);
		return;
	}

	if (!source) {
		PlayCurrentTrack();
		return;
	}

	const enum obs_media_state state = obs_source_media_get_state(source);
	if (state == OBS_MEDIA_STATE_PLAYING)
		obs_source_media_play_pause(source, true);
	else if (state == OBS_MEDIA_STATE_PAUSED)
		obs_source_media_play_pause(source, false);
	else
		obs_source_media_restart(source);

	UpdatePlaybackButton();
}

void AudioPlaylistPlayer::TogglePlaylist()
{
	const bool showPlaylist = !playlistPanel->isVisible();
	playlistPanel->setVisible(showPlaylist);
	playlistButton->setText(QTStr(showPlaylist ? "MusicPlayer.HidePlaylist" : "MusicPlayer.ShowPlaylist"));
}

void AudioPlaylistPlayer::CreatePlaylist()
{
	bool accepted = false;
	const QString name = QInputDialog::getText(this, QTStr("MusicPlayer.Playlist.Create"),
						  QTStr("MusicPlayer.Playlist.Name"), QLineEdit::Normal, QString(),
						  &accepted)
				    .trimmed();
	if (!accepted)
		return;
	if (name.isEmpty()) {
		QMessageBox::warning(this, QTStr("MusicPlayer.Playlist.Create"),
				     QTStr("MusicPlayer.Playlist.NameRequired"));
		return;
	}

	for (const Playlist &playlist : playlists) {
		if (playlist.name.compare(name, Qt::CaseInsensitive) == 0) {
			QMessageBox::warning(this, QTStr("MusicPlayer.Playlist.Create"),
					     QTStr("MusicPlayer.Playlist.NameExists"));
			return;
		}
	}

	playlists.append({name, {}, {}});
	currentPlaylist = playlists.size() - 1;
	RefreshPlaylistSelector();
	RefreshPlaylist();
	UpdatePlaybackButton();
	SavePlaylists();
}

void AudioPlaylistPlayer::RenamePlaylist()
{
	if (currentPlaylist < 0 || currentPlaylist >= playlists.size())
		return;

	bool accepted = false;
	const QString name = QInputDialog::getText(this, QTStr("MusicPlayer.Playlist.Rename"),
						  QTStr("MusicPlayer.Playlist.Name"), QLineEdit::Normal,
						  playlists.at(currentPlaylist).name, &accepted)
				    .trimmed();
	if (!accepted)
		return;
	if (name.isEmpty()) {
		QMessageBox::warning(this, QTStr("MusicPlayer.Playlist.Rename"),
				     QTStr("MusicPlayer.Playlist.NameRequired"));
		return;
	}

	for (int index = 0; index < playlists.size(); ++index) {
		if (index != currentPlaylist && playlists.at(index).name.compare(name, Qt::CaseInsensitive) == 0) {
			QMessageBox::warning(this, QTStr("MusicPlayer.Playlist.Rename"),
					     QTStr("MusicPlayer.Playlist.NameExists"));
			return;
		}
	}

	playlists[currentPlaylist].name = name;
	RefreshPlaylistSelector();
	SavePlaylists();
}

void AudioPlaylistPlayer::SelectPlaylist(int index)
{
	if (index < 0 || index >= playlists.size() || index == currentPlaylist)
		return;

	currentPlaylist = index;
	RefreshPlaylist();
	UpdatePlaybackButton();
	SavePlaylists();
}

void AudioPlaylistPlayer::RemoveSelectedTrack()
{
	if (currentPlaylist < 0 || currentPlaylist >= playlists.size())
		return;

	const QTreeWidgetItem *item = playlistWidget->currentItem();
	if (!item)
		return;

	Playlist &playlist = playlists[currentPlaylist];
	const int removedIndex = item->data(0, Qt::UserRole).toInt();
	if (removedIndex < 0 || removedIndex >= playlist.tracks.size())
		return;

	const bool removedCurrentTrack = playbackPlaylist == currentPlaylist && removedIndex == playbackTrack;
	if (removedCurrentTrack && source)
		obs_source_media_stop(source);

	QSet<int> updatedPlayedTracks;
	for (int playedIndex : playlist.playedTracks) {
		if (playedIndex < removedIndex)
			updatedPlayedTracks.insert(playedIndex);
		else if (playedIndex > removedIndex)
			updatedPlayedTracks.insert(playedIndex - 1);
	}
	playlist.playedTracks = std::move(updatedPlayedTracks);
	playlist.tracks.removeAt(removedIndex);

	if (removedCurrentTrack)
		playbackTrack = -1;
	else if (playbackPlaylist == currentPlaylist && playbackTrack > removedIndex)
		--playbackTrack;

	SavePlaylists();
	RefreshPlaylist();
	UpdateTrackLabel();
	if (removedCurrentTrack)
		ResetProgress();
	UpdatePlaybackButton();

	if (removedCurrentTrack)
		PlayNextTrack();
}

void AudioPlaylistPlayer::PlaySelectedTrack()
{
	const QTreeWidgetItem *item = playlistWidget->currentItem();
	if (!item)
		return;

	PlayTrack(currentPlaylist, item->data(0, Qt::UserRole).toInt());
}

void AudioPlaylistPlayer::HandleMediaEnded()
{
	if (!source || obs_source_media_get_state(source) != OBS_MEDIA_STATE_ENDED || playbackTrack < 0)
		return;

	if (playbackPlaylist < 0 || playbackPlaylist >= playlists.size())
		return;
	playlists[playbackPlaylist].playedTracks.insert(playbackTrack);
	SavePlaylists();
	playbackTrack = -1;
	RefreshPlaylist();
	PlayNextTrackInPlaylist(playbackPlaylist);
}

void AudioPlaylistPlayer::UpdateProgress()
{
	if (!source || playbackTrack < 0) {
		UpdatePlaybackButton();
		return;
	}

	const int64_t duration = obs_source_media_get_duration(source);
	const int64_t position = obs_source_media_get_time(source);
	if (duration > 0) {
		progressSlider->setEnabled(true);
		if (!progressSlider->isSliderDown())
			progressSlider->setValue((int)std::clamp(position * 1000 / duration, int64_t(0), int64_t(1000)));
	} else {
		progressSlider->setEnabled(false);
		progressSlider->setValue(0);
	}

	positionLabel->setText(FormatTime(position));
	durationLabel->setText(FormatTime(duration));
	UpdatePlaybackButton();
}

void AudioPlaylistPlayer::UpdateTrackLabel()
{
	if (playbackPlaylist < 0 || playbackPlaylist >= playlists.size() || playbackTrack < 0 ||
	    playbackTrack >= playlists.at(playbackPlaylist).tracks.size()) {
		trackLabel->setText(QTStr("MusicPlayer.NoTrack"));
		return;
	}

	const Playlist &playlist = playlists.at(playbackPlaylist);
	const QString fileName = QFileInfo(playlist.tracks.at(playbackTrack)).fileName();
	trackLabel->setText(QTStr("MusicPlayer.TrackOf")
				    .arg(playbackTrack + 1)
				    .arg(playlist.tracks.size())
				    .arg(fileName));
}

int AudioPlaylistPlayer::NextUnplayedTrack(int playlistIndex) const
{
	if (playlistIndex < 0 || playlistIndex >= playlists.size())
		return -1;

	const Playlist &playlist = playlists.at(playlistIndex);
	for (int index = 0; index < playlist.tracks.size(); ++index) {
		if (!playlist.playedTracks.contains(index) &&
		    !(playbackPlaylist == playlistIndex && index == playbackTrack))
			return index;
	}

	return -1;
}

void AudioPlaylistPlayer::RefreshPlaylist()
{
	playlistWidget->clear();
	if (currentPlaylist < 0 || currentPlaylist >= playlists.size()) {
		removeTrackButton->setEnabled(false);
		return;
	}

	removeTrackButton->setEnabled(false);
	const Playlist &playlist = playlists.at(currentPlaylist);

	const QPalette palette = playlistWidget->palette();
	const QColor playedColor = palette.color(QPalette::Disabled, QPalette::Text);
	const QColor currentBackground = palette.color(QPalette::Highlight);
	const QColor currentForeground = palette.color(QPalette::HighlightedText);

	for (int index = 0; index < playlist.tracks.size(); ++index) {
		auto *item = new QTreeWidgetItem(playlistWidget);
		item->setText(0, QFileInfo(playlist.tracks.at(index)).fileName());
		item->setData(0, Qt::UserRole, index);
		item->setToolTip(0, playlist.tracks.at(index));

		if (playbackPlaylist == currentPlaylist && index == playbackTrack) {
			item->setText(1, QTStr("MusicPlayer.Playlist.Current"));
			for (int column = 0; column < playlistWidget->columnCount(); ++column) {
				item->setBackground(column, currentBackground);
				item->setForeground(column, currentForeground);
			}
		} else if (playlist.playedTracks.contains(index)) {
			item->setText(1, QTStr("MusicPlayer.Playlist.Played"));
			for (int column = 0; column < playlistWidget->columnCount(); ++column)
				item->setForeground(column, playedColor);
		} else {
			item->setText(1, QTStr("MusicPlayer.Playlist.Waiting"));
		}

		if (playbackPlaylist == currentPlaylist && index == playbackTrack)
			playlistWidget->setCurrentItem(item);
	}
	removeTrackButton->setEnabled(playlistWidget->currentItem() != nullptr);
}

void AudioPlaylistPlayer::UpdatePlaybackButton()
{
	const bool hasTracks = (currentPlaylist >= 0 && currentPlaylist < playlists.size() &&
				!playlists.at(currentPlaylist).tracks.isEmpty()) ||
			       (playbackPlaylist >= 0 && playbackPlaylist < playlists.size() && playbackTrack >= 0);
	previousButton->setEnabled(hasTracks);
	const int playlistIndex = playbackTrack >= 0 && playbackPlaylist >= 0 && playbackPlaylist < playlists.size()
					  ? playbackPlaylist
					  : currentPlaylist;
	nextButton->setEnabled(NextUnplayedTrack(playlistIndex) >= 0);
	playPauseButton->setEnabled(hasTracks);

	const bool playing = source && obs_source_media_get_state(source) == OBS_MEDIA_STATE_PLAYING;
	playPauseButton->setIcon(QIcon(playing ? QStringLiteral(":/res/images/media/media_pause.svg")
					       : QStringLiteral(":/res/images/media/media_play.svg")));
	playPauseButton->setToolTip(QTStr(playing ? "MusicPlayer.Pause" : "MusicPlayer.Play"));
}

void AudioPlaylistPlayer::LoadPlaylists()
{
	const char *json = config_get_string(App()->GetUserConfig(), "MusicPlayer", "Playlists");
	if (json && *json) {
		QJsonParseError error;
		const QJsonDocument document = QJsonDocument::fromJson(QByteArray(json), &error);
		if (error.error != QJsonParseError::NoError) {
			blog(LOG_WARNING, "Could not load music playlists from user config: %s",
			     QT_TO_UTF8(error.errorString()));
		} else if (!document.isArray()) {
			blog(LOG_WARNING, "Could not load music playlists from user config: expected a JSON array");
		} else {
			for (const QJsonValue &value : document.array()) {
				if (!value.isObject())
					continue;
				const QJsonObject object = value.toObject();
				Playlist playlist;
				playlist.name = object.value(QStringLiteral("name")).toString().trimmed();
				const QJsonArray tracksArray = object.value(QStringLiteral("tracks")).toArray();
				for (const QJsonValue &track : tracksArray) {
					if (track.isString() && !track.toString().isEmpty())
						playlist.tracks.append(track.toString());
				}
				const QJsonArray playedArray = object.value(QStringLiteral("played")).toArray();
				for (const QJsonValue &played : playedArray) {
					if (played.isDouble()) {
						const int index = played.toInt(-1);
						if (index >= 0 && index < playlist.tracks.size())
							playlist.playedTracks.insert(index);
					}
				}

				if (!playlist.name.isEmpty())
					playlists.append(std::move(playlist));
			}
		}
	}

	if (playlists.isEmpty())
		playlists.append({QTStr("MusicPlayer.Playlist.DefaultName"), {}, {}});

	const int savedPlaylist = config_get_int(App()->GetUserConfig(), "MusicPlayer", "CurrentPlaylist");
	currentPlaylist = std::clamp(savedPlaylist, 0, static_cast<int>(playlists.size()) - 1);
}

void AudioPlaylistPlayer::SavePlaylists()
{
	QJsonArray playlistArray;
	for (const Playlist &playlist : playlists) {
		QJsonObject object;
		object.insert(QStringLiteral("name"), playlist.name);

		QJsonArray tracksArray;
		for (const QString &track : playlist.tracks)
			tracksArray.append(track);
		object.insert(QStringLiteral("tracks"), tracksArray);

		QJsonArray playedArray;
		QList<int> sortedPlayedTracks = playlist.playedTracks.values();
		std::sort(sortedPlayedTracks.begin(), sortedPlayedTracks.end());
		for (int index : sortedPlayedTracks)
			playedArray.append(index);
		object.insert(QStringLiteral("played"), playedArray);
		playlistArray.append(object);
	}

	const QByteArray json = QJsonDocument(playlistArray).toJson(QJsonDocument::Compact);
	config_set_string(App()->GetUserConfig(), "MusicPlayer", "Playlists", json.constData());
	config_set_int(App()->GetUserConfig(), "MusicPlayer", "CurrentPlaylist", currentPlaylist);
	if (config_save_safe(App()->GetUserConfig(), "tmp", nullptr) != CONFIG_SUCCESS)
		blog(LOG_ERROR, "Could not save music playlists to user config");
}

void AudioPlaylistPlayer::RefreshPlaylistSelector()
{
	const QSignalBlocker blocker(playlistSelector);
	playlistSelector->clear();
	for (const Playlist &playlist : playlists)
		playlistSelector->addItem(playlist.name);
	playlistSelector->setCurrentIndex(currentPlaylist);
	renamePlaylistButton->setEnabled(currentPlaylist >= 0 && currentPlaylist < playlists.size());
}

void AudioPlaylistPlayer::ResetProgress()
{
	progressSlider->setEnabled(false);
	progressSlider->setValue(0);
	positionLabel->setText(QStringLiteral("00:00"));
	durationLabel->setText(QStringLiteral("00:00"));
}

void AudioPlaylistPlayer::SeekToPosition()
{
	if (!source || playbackTrack < 0)
		return;

	const int64_t duration = obs_source_media_get_duration(source);
	if (duration <= 0)
		return;

	obs_source_media_set_time(source, duration * progressSlider->value() / 1000);
}

QString AudioPlaylistPlayer::FormatTime(int64_t milliseconds) const
{
	const int totalSeconds = (int)std::max<int64_t>(0, milliseconds / 1000);
	const int hours = totalSeconds / 3600;
	const int minutes = (totalSeconds / 60) % 60;
	const int seconds = totalSeconds % 60;
	if (hours > 0)
		return QStringLiteral("%1:%2:%3").arg(hours, 2, 10, QLatin1Char('0')).arg(minutes, 2, 10, QLatin1Char('0')).arg(
			seconds, 2, 10, QLatin1Char('0'));

	return QStringLiteral("%1:%2").arg(totalSeconds / 60, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10,
											     QLatin1Char('0'));
}
