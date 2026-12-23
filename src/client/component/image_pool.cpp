#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"

#include <utils/hook.hpp>

// Gives images that are not streamed their own list, since the 2026 files need more than the engine has room for
namespace image_pool
{
	namespace
	{
		constexpr auto image_size = sizeof(game::GfxImage);
		constexpr size_t engine_count = 13792;
		constexpr size_t steam_2026_count = 14816;
		constexpr size_t extra_count = steam_2026_count - engine_count + 1; // One engine image is the spare

		union pool_entry
		{
			pool_entry* next;
			game::GfxImage image;
		};

		static_assert(sizeof(pool_entry) == 0x68);

		pool_entry extra_images[extra_count]{};
		pool_entry* extra_free{};
		bool use_extra{};
		uint32_t spare_index{};

		pool_entry*(*engine_alloc)(pool_entry** pool){};
		void*(*engine_free)(pool_entry** pool, void* unused, pool_entry* item){};
		void(*engine_init)(pool_entry** pool, int count){};

		utils::hook::detour link_asset_hook;
		utils::hook::detour copy_streaming_hook;
		utils::hook::detour clear_streaming_hook;
		utils::hook::detour add_streaming_hook;

		size_t engine_images()
		{
			return SELECT_VALUE(0x142870E28, 0x14308E998);
		}

		bool is_extra(const void* item)
		{
			return item >= extra_images && item < extra_images + extra_count;
		}

		void init_stub(pool_entry** pool, const int count)
		{
			engine_init(pool, count);

			// An index that stands in for every extra image, always empty and never streamed
			auto* spare = *pool;
			*pool = spare->next;
			std::memset(spare, 0, sizeof(*spare));
			spare_index = static_cast<uint32_t>((reinterpret_cast<size_t>(spare) - engine_images()) / image_size);

			extra_free = nullptr;
			for (auto i = extra_count; i > 0; --i)
			{
				extra_images[i - 1].next = extra_free;
				extra_free = &extra_images[i - 1];
			}
		}

		pool_entry* alloc_stub(pool_entry** pool)
		{
			if (use_extra && extra_free)
			{
				auto* item = extra_free;
				extra_free = item->next;
				return item;
			}

			return engine_alloc(pool);
		}

		void* free_stub(pool_entry** pool, void* unused, pool_entry* item)
		{
			if (!is_extra(item))
			{
				return engine_free(pool, unused, item);
			}

			item->next = extra_free;
			extra_free = item;
			return item;
		}

		bool needs_extra(const game::GfxImage* image)
		{
			if (image->streamed || !image->name || *image->name == ',')
			{
				return false;
			}

			const auto* existing = game::DB_FindXAssetEntry(game::ASSET_TYPE_IMAGE, image->name);
			return !existing || !existing->asset.header.image->streamed;
		}

		void* link_asset_stub(const game::XAssetType type, game::XAssetHeader* header)
		{
			use_extra = type == game::ASSET_TYPE_IMAGE && needs_extra(header->image);
			auto* result = link_asset_hook.invoke<void*>(type, header);
			use_extra = false;
			return result;
		}

		void clear_spare()
		{
			std::memset(reinterpret_cast<void*>(SELECT_VALUE(0x14316FA00, 0x143C80B00) + 96ull * spare_index), 0, 96);
			reinterpret_cast<uint32_t*>(SELECT_VALUE(0x14313DB00, 0x143C4E900))[spare_index] = 0;
			reinterpret_cast<uint32_t*>(SELECT_VALUE(0x1432B3200, 0x143DC4300))[spare_index / 32] &= ~(0x80000000u >> (spare_index % 32));
		}

		int64_t copy_streaming_stub(const game::GfxImage* from, const game::GfxImage* to, const int mode)
		{
			// An extra image counts as the spare slot, which has no streaming data
			const auto result = copy_streaming_hook.invoke<int64_t>(from, to, mode);
			if (is_extra(from) || is_extra(to))
			{
				clear_spare();
			}
			return result;
		}

		void clear_streaming_stub(game::GfxImage* item)
		{
			if (!is_extra(item))
			{
				clear_streaming_hook.invoke<void>(item);
			}
		}

		void add_streaming_stub(game::GfxImage* item)
		{
			if (!is_extra(item))
			{
				add_streaming_hook.invoke<void>(item);
			}
		}

		// The engine's version changes rax, rcx and rdx only, and its callers may count on that
		void* index_stub()
		{
			return utils::hook::assemble([](utils::hook::assembler& a)
			{
				const auto spare = a.newLabel();

				a.mov(rax, engine_images());
				a.sub(rcx, rax);
				a.cmp(rcx, static_cast<uint32_t>(engine_count * image_size));
				a.jae(spare);

				a.mov(rax, rcx);
				a.xor_(edx, edx);
				a.mov(ecx, static_cast<uint32_t>(image_size));
				a.div(rcx);
				a.ret();

				a.bind(spare);
				a.mov(rax, reinterpret_cast<size_t>(&spare_index));
				a.mov(eax, dword_ptr(rax));
				a.ret();
			});
		}

		template <typename T>
		void replace_handler(const size_t table, T& original, T replacement)
		{
			auto* slot = reinterpret_cast<T*>(table + sizeof(void*) * game::ASSET_TYPE_IMAGE);
			original = *slot;
			utils::hook::set(slot, replacement);
		}
	}

	class component final : public component_interface
	{
	public:
		void post_unpack() override
		{
			if (game::environment::is_dedi())
			{
				return;
			}

			replace_handler(SELECT_VALUE(0x140804470, 0x1409B3EB0), engine_init, &init_stub);
			replace_handler(SELECT_VALUE(0x140804F10, 0x1409B4970), engine_alloc, &alloc_stub);
			replace_handler(SELECT_VALUE(0x140804250, 0x1409B3C90), engine_free, &free_stub);

			link_asset_hook.create(SELECT_VALUE(0x14017F390, 0x1402708F0), link_asset_stub);
			copy_streaming_hook.create(SELECT_VALUE(0x140186260, 0x140279740), copy_streaming_stub);
			clear_streaming_hook.create(SELECT_VALUE(0x1401879A0, 0x14027B120), clear_streaming_stub);
			add_streaming_hook.create(SELECT_VALUE(0x1401866A0, 0x140279B80), add_streaming_stub);

			utils::hook::jump(SELECT_VALUE(0x14017E670, 0x14026FAB0), index_stub(), true);
		}
	};
}

REGISTER_COMPONENT(image_pool::component)
