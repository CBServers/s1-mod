#pragma once

namespace ipc
{
	bool is_connected();

	// Queues one newline-terminated JSON line for the launcher; dropped, and false, if the pipe is down.
	bool send_message(std::string line);

	// Push a presence update now, ahead of whatever is sent next (main thread only).
	void send_presence();

	// Push a presence update on the next main-thread frame instead of waiting for the 2s tick.
	void flush_presence();
}
