#pragma once

class ENGINE_API CMp4Surface
{
public:
	CMp4Surface();
	~CMp4Surface();
	CMp4Surface(const CMp4Surface&) = delete;
	CMp4Surface& operator=(const CMp4Surface&) = delete;

	static bool Find(string_path& path, LPCSTR name);
	bool Load(LPCSTR path);
	void Play(bool looped, u32 time);
	void Pause(bool state, u32 time);
	void Stop();
	bool Update(u32 time);
	bool CopyFrame(void* pixels, u32 pitch, bool redFirst);
	bool IsPlaying() const { return m_playing; }
	u32 Width() const { return m_width; }
	u32 Height() const { return m_height; }

private:
	struct Decoder;
	Decoder* m_decoder;
	u32 m_width = 0;
	u32 m_height = 0;
	u32 m_start = 0;
	u32 m_pauseTime = 0;
	bool m_playing = false;
	bool m_paused = false;
	bool m_looped = false;
	bool m_rewind = false;
};
