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

#pragma once

#include <obs.hpp>

#include <QSet>
#include <QStringList>
#include <QVector>
#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class QTimer;
class QTreeWidget;

class AudioPlaylistPlayer : public QWidget {
	Q_OBJECT

public:
	explicit AudioPlaylistPlayer(QWidget *parent = nullptr);
	~AudioPlaylistPlayer() override;

private slots:
	void ChooseFile();
	void ChooseFolder();
	void PlayPreviousTrack();
	void PlayNextTrack();
	void TogglePlayback();
	void TogglePlaylist();
	void PlaySelectedTrack();
	void CreatePlaylist();
	void RenamePlaylist();
	void SelectPlaylist(int index);
	void RemoveSelectedTrack();
	void HandleMediaEnded();
	void UpdateProgress();

private:
	struct Playlist {
		QString name;
		QStringList tracks;
		QSet<int> playedTracks;
	};

	void AddTracks(const QStringList &tracks);
	void LoadPlaylists();
	void SavePlaylists();
	void RefreshPlaylistSelector();
	void ResetProgress();
	void PlayTrack(int playlistIndex, int index);
	void PlayCurrentTrack();
	void PlayNextTrackInPlaylist(int playlistIndex);
	int NextUnplayedTrack(int playlistIndex) const;
	void RefreshPlaylist();
	void UpdateTrackLabel();
	void UpdatePlaybackButton();
	void SeekToPosition();
	QString FormatTime(int64_t milliseconds) const;

	QVector<Playlist> playlists;
	int currentPlaylist = -1;
	int playbackPlaylist = -1;
	int playbackTrack = -1;
	OBSSourceAutoRelease source;
	OBSSignal mediaEndedSignal;
	QPushButton *playlistButton = nullptr;
	QPushButton *createPlaylistButton = nullptr;
	QPushButton *renamePlaylistButton = nullptr;
	QPushButton *removeTrackButton = nullptr;
	QComboBox *playlistSelector = nullptr;
	QLabel *trackLabel = nullptr;
	QLabel *positionLabel = nullptr;
	QLabel *durationLabel = nullptr;
	QSlider *progressSlider = nullptr;
	QPushButton *playPauseButton = nullptr;
	QPushButton *previousButton = nullptr;
	QPushButton *nextButton = nullptr;
	QWidget *playlistPanel = nullptr;
	QTreeWidget *playlistWidget = nullptr;
	QTimer *progressTimer = nullptr;
	bool sourceActive = false;
};
