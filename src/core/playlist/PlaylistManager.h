#pragma once
#include "models/Track.h"
#include <vector>
#include <string>
#include <functional>
#include <mutex>

enum class RepeatMode { None, One, All };

class PlaylistManager {
public:
    PlaylistManager() = default;
    ~PlaylistManager() = default;

    void SetTracks(const std::vector<Track>& tracks);
    void AddTrack(const Track& track);
    void AppendTracks(const std::vector<Track>& tracks);
    void InsertTrack(int position, const Track& track);
    void PlayTrackNow(const Track& track);
    void PlayTrackAt(int index);
    void PlayTrack(const Track& track);
    void Next();
    void Previous();
    void JumpTo(int index);

    bool HasTracks() const;
    bool IsShuffle() const;

    Track GetCurrentTrack() const;
    int GetCurrentAbsoluteIndex() const;
    bool HasCurrentTrack() const;
    Track PeekNextTrack() const;

    void JumpToQueueIndex(int index);
    void RemoveQueueTrack(int index);

    void RemoveTrack(int index);
    int FindTrackIndexById(const std::string& trackId) const;
    bool HasUpcomingTrackById(const std::string& trackId) const;
    bool RemoveUpcomingTrackById(const std::string& trackId);
    void MoveTrack(int fromIndex, int toIndex);

    void ToggleShuffle();
    void SetShuffle(bool enable);
    void ToggleRepeat();
    int GetRepeatMode() const;
    void SetRepeatMode(int mode);
    void RestoreShuffleQueue(const std::vector<std::string>& shuffledIds);

    void Clear();
    void ClearKeepActive();
    void TruncateQueueAfterCurrent();
    void SetActiveTrack(const Track& track);
    void AlignWithActiveTrack();
    void UpdateTrackLibraryStatus(const std::string& trackId, bool isLibrary, const std::string& resolvedNewId = "");

    bool IsLibraryQueue() const { return m_isLibraryQueue; }
    void SetIsLibraryQueue(bool isLib) { m_isLibraryQueue = isLib; }

    std::function<void(const Track&)> OnTrackRequested;
    size_t GetQueueSize() const;
    int GetCurrentQueueIndex() const;
    std::vector<Track> GetQueueSlice(size_t offset, size_t count) const;
    std::vector<Track> GetQueueTracks() const;
    std::vector<Track> GetAllTracks() const;

private:
    std::vector<Track> m_tracks;
    std::vector<int> m_playQueue;
    int m_queueIndex = 0;
    Track m_activeTrack;

    bool m_isShuffle = false;
    bool m_isLibraryQueue = true;
    bool m_stopAfterCurrent = false;
    RepeatMode m_repeatMode = RepeatMode::All;

    mutable std::mutex m_mutex;

    void RebuildQueue(bool keepCurrentTrack);
};
