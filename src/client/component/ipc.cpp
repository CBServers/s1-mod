#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include "ipc.hpp"
#include "discord.hpp"
#include "friends.hpp"
#include "nat.hpp"
#include "party/native.hpp"
#include "network.hpp"
#include "party/privacy.hpp"
#include "party/relaunch.hpp"
#include "scheduler.hpp"
#include "toast.hpp"

#include <utils/concurrency.hpp>
#include <utils/thread.hpp>

#include <rapidjson/document.h>
#include <rapidjson/writer.h>
#include <rapidjson/stringbuffer.h>

#include <version.hpp>

#include <atomic>
#include <deque>
#include <thread>

// Streams live presence to the launcher over a named pipe, and routes launcher-driven joins.
namespace ipc
{
	namespace
	{
		constexpr auto* PIPE_NAME = L"\\\\.\\pipe\\cbservers-launcher";

		std::atomic_bool stop_io{false};
		std::atomic_bool force_resend{false};
		std::atomic_bool pipe_connected{false};
		std::thread io_thread;

		utils::concurrency::container<std::deque<std::string>>& get_queue()
		{
			static utils::concurrency::container<std::deque<std::string>> queue;
			return queue;
		}

		void enqueue(std::string line)
		{
			get_queue().access([&](std::deque<std::string>& queue)
			{
				queue.push_back(std::move(line));
			});
		}

		std::string serialize_presence(const discord::presence_state& state)
		{
			rapidjson::Document doc;
			doc.SetObject();
			auto& allocator = doc.GetAllocator();

			doc.AddMember(rapidjson::StringRef("type"), rapidjson::StringRef("presence"), allocator);

			const auto add_to = [&](rapidjson::Value& object, const char* key, const std::string& value)
			{
				rapidjson::Value json_value;
				json_value.SetString(value.data(), static_cast<rapidjson::SizeType>(value.size()), allocator);
				object.AddMember(rapidjson::StringRef(key), json_value, allocator);
			};

			const auto add = [&](const char* key, const std::string& value)
			{
				add_to(doc, key, value);
			};

			add("map", state.mapname);
			add("mapDisplay", state.map_display);
			add("mode", state.mode);
			add("gametype", state.gametype);
			add("gametypeRaw", state.gametype_raw);
			add("serverName", state.server_name);
			add("matchId", state.match_id);
			doc.AddMember(rapidjson::StringRef("players"), state.players, allocator);
			doc.AddMember(rapidjson::StringRef("maxPlayers"), state.max_players, allocator);
			doc.AddMember(rapidjson::StringRef("openable"), state.openable, allocator);

			if (state.party_privacy)
			{
				rapidjson::Value setting(rapidjson::kObjectType);
				add_to(setting, "level", state.party_privacy->level);
				setting.AddMember(rapidjson::StringRef("canChange"), state.party_privacy->can_change, allocator);
				doc.AddMember(rapidjson::StringRef("partyPrivacy"), setting, allocator);
			}

			// Omitted when not joinable.
			const auto add_transport = [&](const char* key, const std::optional<discord::join_transport>& transport)
			{
				if (!transport)
				{
					return;
				}

				rapidjson::Value t(rapidjson::kObjectType);
				if (transport->is_nat)
				{
					add_to(t, "kind", "nat");
					add_to(t, "token", transport->token);

					rapidjson::Value rv(rapidjson::kObjectType);
					add_to(rv, "host", transport->rendezvous_host);
					rv.AddMember(rapidjson::StringRef("port"), transport->rendezvous_port, allocator);
					t.AddMember(rapidjson::StringRef("rendezvous"), rv, allocator);

					if (!transport->fallback_ip.empty())
					{
						rapidjson::Value fb(rapidjson::kObjectType);
						add_to(fb, "ip", transport->fallback_ip);
						fb.AddMember(rapidjson::StringRef("port"), transport->fallback_port, allocator);
						t.AddMember(rapidjson::StringRef("fallback"), fb, allocator);
					}
				}
				else
				{
					add_to(t, "kind", "direct");
					add_to(t, "ip", transport->ip);
					t.AddMember(rapidjson::StringRef("port"), transport->port, allocator);
				}

				doc.AddMember(rapidjson::StringRef(key), t, allocator);
			};

			const auto offer = discord::get_join_offer();
			add_transport("transport", offer.join);
			add_transport("inviteTransport", offer.invite);
			if (offer.direct_join)
			{
				doc.AddMember(rapidjson::StringRef("directJoin"), *offer.direct_join, allocator);
			}

			rapidjson::StringBuffer buffer;
			rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
			doc.Accept(writer);

			return std::string(buffer.GetString(), buffer.GetSize()) + "\n";
		}

		// Runs on the main pipeline (touches game state). Throttled to changes in presence.
		void stream_presence()
		{
			static std::string last_sent;

			if (force_resend.exchange(false))
			{
				last_sent.clear();
			}

			auto line = serialize_presence(discord::get_presence_state());
			if (line == last_sent)
			{
				return;
			}

			last_sent = line;
			enqueue(std::move(line));
		}

		bool write_all(const HANDLE pipe, const std::string& data)
		{
			DWORD written = 0;
			return WriteFile(pipe, data.data(), static_cast<DWORD>(data.size()), &written, nullptr)
				&& written == static_cast<DWORD>(data.size());
		}

		std::string jstr(const rapidjson::Value& value, const char* key)
		{
			return (value.HasMember(key) && value[key].IsString()) ? value[key].GetString() : std::string();
		}

		int jint(const rapidjson::Value& value, const char* key)
		{
			return (value.HasMember(key) && value[key].IsInt()) ? value[key].GetInt() : 0;
		}

		bool jbool(const rapidjson::Value& value, const char* key)
		{
			return value.HasMember(key) && value[key].IsBool() && value[key].GetBool();
		}

		// Full friends snapshot from the launcher; parsed on the io thread, the store swap is thread-safe.
		void handle_friends(const rapidjson::Value& doc)
		{
			if (!game::environment::is_mp() || !doc.HasMember("friends") || !doc["friends"].IsArray())
			{
				return;
			}

			std::vector<friends::friend_record> entries;
			for (const auto& item : doc["friends"].GetArray())
			{
				if (!item.IsObject())
				{
					continue;
				}

				friends::friend_record record{};
				record.id = jstr(item, "id");
				record.key = jstr(item, "discordId");
				if (record.key.empty())
				{
					record.key = jstr(item, "cbId");
				}
				record.name = jstr(item, "name");
				record.status = jstr(item, "status");

				if (item.HasMember("game") && item["game"].IsObject())
				{
					const auto& g = item["game"];
					record.game_id = jstr(g, "id");
					record.in_game = record.game_id == "s1x";
					record.mode = jstr(g, "mode");
					record.map = jstr(g, "map");
					record.gametype = jstr(g, "gametype");
					record.same_match = record.in_game && jbool(g, "sameMatch");
					record.joinable = record.in_game && jbool(g, "joinable") && !record.same_match;
				}

				if (!record.id.empty() && !record.name.empty())
				{
					entries.push_back(std::move(record));
				}
			}

			friends::apply_snapshot(std::move(entries));
		}

		// Passive heads-up for an incoming invite or knock; answering still happens in the launcher.
		void handle_notify(const rapidjson::Value& doc)
		{
			const auto kind = jstr(doc, "kind");
			if (kind != "invite" && kind != "join-request")
			{
				return;
			}

			auto from = toast::sanitize_name(jstr(doc, "from"));
			if (from.empty())
			{
				from = "A friend";
			}

			// Io thread only. Keeps a burst of notices from stacking LUI calls.
			static std::chrono::steady_clock::time_point last_toast{};
			static std::string last_key;

			const auto now = std::chrono::steady_clock::now();
			const auto key = kind + ":" + from;
			if (now - last_toast < 3s || (key == last_key && now - last_toast < 15s))
			{
				return;
			}

			last_toast = now;
			last_key = key;

			if (kind == "invite")
			{
				toast::show("INVITE", from + " invited you", "Accept in CB Launcher");
			}
			else
			{
				toast::show("JOIN REQUEST", from + " wants to join", native_party::is_enabled()
					? "Approve in CB Launcher" : "Approve in CB Launcher to open your match");
			}
		}

		void send_ack(const char* type, const std::string& id, const bool accepted)
		{
			// Through rapidjson so a hostile/odd id can't splice or break the line protocol.
			rapidjson::Document ack;
			ack.SetObject();
			auto& allocator = ack.GetAllocator();
			ack.AddMember(rapidjson::StringRef("type"), rapidjson::StringRef(type), allocator);
			rapidjson::Value id_value;
			id_value.SetString(id.data(), static_cast<rapidjson::SizeType>(id.size()), allocator);
			ack.AddMember(rapidjson::StringRef("id"), id_value, allocator);
			ack.AddMember(rapidjson::StringRef("accepted"), accepted, allocator);

			rapidjson::StringBuffer buffer;
			rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
			ack.Accept(writer);
			enqueue(std::string(buffer.GetString(), buffer.GetSize()) + "\n");
		}

		bool is_valid_id(const std::string& id)
		{
			return !id.empty() && id.size() <= 64 && std::ranges::all_of(id, [](const char c)
			{
				return std::isalnum(static_cast<unsigned char>(c)) || c == '-';
			});
		}

		// The launcher believes the presence, so that goes out before the answer.
		void handle_set_party_privacy(const rapidjson::Value& doc)
		{
			const auto id = jstr(doc, "id");
			if (!native_party::is_enabled() || !is_valid_id(id))
			{
				return;
			}

			scheduler::once([id, level = party_privacy::find_level(jstr(doc, "level"))]
			{
				const auto accepted = level && party_privacy::is_available() && party_privacy::menu::can_edit();
				if (accepted)
				{
					party_privacy::set_level(*level);
				}

				send_presence();
				send_ack("party-privacy-ack", id, accepted);
			}, scheduler::pipeline::main);
		}

		// Launcher-approved knock/invite: open as far as that needs, ack, and push the transport immediately.
		void handle_open_match()
		{
			scheduler::once([]
			{
				const auto was_closed = nat::can_open_to_friends();
				const auto opened = nat::open_to_friends();
				const auto ack = std::string(R"({"type":"open-match-ack","opened":)") + (opened ? "true" : "false") + "}\n";
				if (native_party::is_enabled())
				{
					send_presence();
					enqueue(ack);
					return;
				}

				enqueue(ack);
				send_presence();

				if (was_closed && opened)
				{
					toast::show("OPEN TO FRIENDS", "Friends can now join this match.");
				}
			}, scheduler::pipeline::main);
		}

		std::string read_endpoint(const rapidjson::Value& value)
		{
			const auto ip = jstr(value, "ip");
			const auto port = jint(value, "port");
			return !ip.empty() && port > 0 ? ip + ":" + std::to_string(port) : std::string{};
		}

		std::string read_fallback(const rapidjson::Value& transport)
		{
			return transport.HasMember("fallback") && transport["fallback"].IsObject() ? read_endpoint(transport["fallback"]) : std::string{};
		}

		// Accepting an invite for a running game: route the transport (data, never a console string), then ack.
		void handle_connect(const rapidjson::Value& doc)
		{
			std::string token = "-";
			std::string address;

			if (doc.HasMember("transport") && doc["transport"].IsObject())
			{
				const auto& t = doc["transport"];
				const auto kind = jstr(t, "kind");
				if (kind == "direct")
				{
					address = read_endpoint(t);
				}
				else if (kind == "nat")
				{
					token = jstr(t, "token");
					address = read_fallback(t);
				}
			}

			const bool accepted = !address.empty() || (token != "-" && !token.empty());
			if (accepted)
			{
				// Defer until the game is ready; a cold-launched invite arrives mid-load and would crash.
				discord::queue_join(token, address);
			}

			send_ack("connect-ack", jstr(doc, "id"), accepted);
		}

		// Arrives before the engine is unpacked, so none of its functions may be used here.
		bool is_usable_endpoint(const std::string& endpoint)
		{
			const auto separator = endpoint.rfind(':');
			if (separator == std::string::npos)
			{
				return false;
			}

			game::netadr_s address{};
			address.type = game::NA_IP;
			const auto port = std::atoi(endpoint.data() + separator + 1);
			if (inet_pton(AF_INET, endpoint.substr(0, separator).data(), address.ip) != 1 || port > std::numeric_limits<uint16_t>::max())
			{
				return false;
			}

			address.port = htons(static_cast<uint16_t>(port));
			return network::is_connectable_address(address);
		}

		// The launcher restarted us for a party in this mode; the join waits until the menu is ready.
		void handle_party_join(const rapidjson::Value& doc)
		{
			static std::string last_id; // io thread only

			const auto id = jstr(doc, "id");
			if (!is_valid_id(id))
			{
				return;
			}

			std::string token;
			std::string address;
			if (doc.HasMember("party") && doc["party"].IsObject())
			{
				const auto& party = doc["party"];
				const auto is_nat = jstr(party, "kind") == "nat";
				token = is_nat ? jstr(party, "token") : "";
				address = is_nat ? read_fallback(party) : jstr(party, "kind") == "direct" ? read_endpoint(party) : "";
			}

			const auto accepted = native_party::is_enabled() && (native_party::is_token(token) || (token.empty() && is_usable_endpoint(address)));
			if (accepted && id != last_id)
			{
				last_id = id;
				discord::queue_party_join(token, address);
			}

			send_ack("party-join-ack", id, accepted);
		}

		// Launcher->client messages: hello-ack and presence-owner carry the ownership signal; connect joins.
		void handle_incoming_line(const std::string& line)
		{
			rapidjson::Document doc;
			doc.Parse(line.data(), line.size());
			if (doc.HasParseError() || !doc.IsObject())
			{
				return;
			}

			if (!doc.HasMember("type") || !doc["type"].IsString())
			{
				return;
			}

			const std::string type = doc["type"].GetString();
			if (type == "hello-ack" || type == "presence-owner")
			{
				if (doc.HasMember("presenceOwner") && doc["presenceOwner"].IsString())
				{
					const std::string owner = doc["presenceOwner"].GetString();
					discord::set_launcher_presence_owner(owner == "launcher");
				}
			}
			else if (type == "connect")
			{
				handle_connect(doc);
			}
			else if (type == "friends")
			{
				handle_friends(doc);
			}
			else if (type == "notify")
			{
				handle_notify(doc);
			}
			else if (type == "open-match")
			{
				handle_open_match();
			}
			else if (type == "set-party-privacy")
			{
				handle_set_party_privacy(doc);
			}
			else if (type == "party-relaunch-ack")
			{
				party_relaunch::handle_ack(jstr(doc, "id"), jbool(doc, "accepted"), jstr(doc, "reason"));
			}
			else if (type == "party-join")
			{
				handle_party_join(doc);
			}
		}

		void interruptible_sleep(const std::chrono::milliseconds total)
		{
			constexpr auto step = 100ms;
			for (auto elapsed = 0ms; elapsed < total && !stop_io; elapsed += step)
			{
				std::this_thread::sleep_for(step);
			}
		}

		HANDLE connect_with_retry()
		{
			while (!stop_io)
			{
				const auto pipe = CreateFileW(PIPE_NAME, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
				                              OPEN_EXISTING, 0, nullptr);
				if (pipe != INVALID_HANDLE_VALUE)
				{
					return pipe;
				}

				// Launcher not running yet (or no free instance) — retry.
				interruptible_sleep(2s);
			}
			return INVALID_HANDLE_VALUE;
		}

		void io_loop()
		{
			while (!stop_io)
			{
				const auto pipe = connect_with_retry();
				if (pipe == INVALID_HANDLE_VALUE)
				{
					break;
				}

				const auto hello = std::string(
						R"({"type":"hello","protocolVersion":1,"game":"s1x","clientVersion":")")
					+ SHORTVERSION + R"(","mode":")" + discord::get_current_mode() + "\"}\n";

				pipe_connected = true;
				bool alive = write_all(pipe, hello);
				force_resend = true; // make the next tick re-stream presence for this connection

				std::string inbuf;

				while (alive && !stop_io)
				{
					std::deque<std::string> pending;
					get_queue().access([&](std::deque<std::string>& queue)
					{
						pending.swap(queue);
					});

					for (const auto& line : pending)
					{
						if (!write_all(pipe, line))
						{
							alive = false;
							break;
						}
					}

					// Detect a broken pipe (launcher gone) and drain incoming messages; friends snapshots run to several KB.
					DWORD available = 0;
					while (alive && !stop_io)
					{
						if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr))
						{
							alive = false;
							break;
						}

						if (available == 0)
						{
							break;
						}

						char scratch[4096];
						DWORD read = 0;
						if (!ReadFile(pipe, scratch, sizeof(scratch), &read, nullptr) || read == 0)
						{
							break;
						}

						inbuf.append(scratch, read);

						size_t newline;
						while ((newline = inbuf.find('\n')) != std::string::npos)
						{
							auto line = inbuf.substr(0, newline);
							inbuf.erase(0, newline + 1);
							if (!line.empty() && line.back() == '\r')
							{
								line.pop_back();
							}
							if (!line.empty())
							{
								handle_incoming_line(line);
							}
						}
					}

					if (alive)
					{
						std::this_thread::sleep_for(200ms);
					}
				}

				pipe_connected = false;
				CloseHandle(pipe);
				// Pipe lost: hand presence back to native RPC (debounced client-side).
				discord::set_launcher_presence_owner(false);
				if (game::environment::is_mp())
				{
					friends::apply_snapshot({});
				}
				get_queue().access([](std::deque<std::string>& queue) { queue.clear(); });
			}
		}
	}

	bool is_connected()
	{
		return pipe_connected;
	}

	bool send_message(std::string line)
	{
		if (!pipe_connected)
		{
			return false;
		}

		if (line.empty() || line.back() != '\n')
		{
			line.push_back('\n');
		}

		enqueue(std::move(line));
		return true;
	}

	void send_presence()
	{
		stream_presence();
	}

	void flush_presence()
	{
		scheduler::once(send_presence, scheduler::pipeline::main);
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			// Dedicated servers don't stream presence.
			if (game::environment::is_dedi())
			{
				return;
			}

			stop_io = false;
			io_thread = utils::thread::create_named_thread("IPC", io_loop);
			scheduler::loop(send_presence, scheduler::pipeline::main, 2s);
		}

		void pre_destroy() override
		{
			stop_io = true;
			if (io_thread.joinable())
			{
				// Nudge any WriteFile/ReadFile blocked on a wedged launcher until the thread observes stop_io.
				while (WaitForSingleObject(io_thread.native_handle(), 100) == WAIT_TIMEOUT)
				{
					CancelSynchronousIo(io_thread.native_handle());
				}
				io_thread.join();
			}
		}
	};
}

#ifndef DEV_BUILD
REGISTER_COMPONENT(ipc::component)
#endif
