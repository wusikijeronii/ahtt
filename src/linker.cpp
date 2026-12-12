#include "linker.hpp"

namespace ahtt
{
    void resolve_includes(parser &p, const acul::path &base_path, io_info &io);

    void append_plain_text(const replace_slot &slot, const acul::path &path, parser &p, ahtt::pos pos, size_t offset,
                           io_info &io)
    {
        LOG_INFO("loading file: %s", path.str().c_str());
        acul::vector<char> file_buffer;
        if (acul::fs::read_binary(path.str(), file_buffer))
            throw acul::runtime_error(acul::format("failed to read file: %s", path.str().c_str()));
        io.emplace_back(path, file_buffer.size());

        auto text_node = acul::make_unique<ahtt::text_node>();
        text_node->text = acul::string(file_buffer.data(), file_buffer.size());
        text_node->pos = pos;
        if (!slot.parent) p.ast[slot.offset + offset] = acul::move(text_node);
        else
        {
            auto *parent = dynamic_cast<parent_node *>(slot.parent);
            if (!parent) throw acul::runtime_error("invalid parent node");
            parent->children[slot.offset + offset] = acul::move(text_node);
        }
    }

    inline void append_template(const replace_slot &slot, parser &p, const acul::path &base_path,
                                const acul::path &path, ptrdiff_t &delta, io_info &io)
    {
        parser inc;
        load_template(path, inc, io);
        resolve_includes(inc, base_path, io);

        const size_t N = inc.ast.size();

        auto &vec = (!slot.parent) ? p.ast : dynamic_cast<parent_node *>(slot.parent)->children;

        const ptrdiff_t pos_signed = static_cast<ptrdiff_t>(slot.offset) + delta;
        if (pos_signed < 0 || static_cast<size_t>(pos_signed) >= vec.size())
            throw acul::runtime_error("include replacement position out of range");
        const size_t pos = static_cast<size_t>(pos_signed);

        if (N == 0)
        {
            vec.erase(vec.begin() + pos);
            delta -= 1;
            return;
        }

        vec.insert(vec.begin() + pos, acul::make_move_iterator(inc.ast.begin()),
                   acul::make_move_iterator(inc.ast.end()));
        vec.erase(vec.begin() + (pos + N));
        delta += static_cast<ptrdiff_t>(N) - 1;
    }

    void resolve_includes(parser &p, const acul::path &base_path, io_info &io)
    {
        acul::vector<acul::pair<acul::string, replace_slot>> to_replace{p.replace_map.begin(), p.replace_map.end()};
        acul::sort(to_replace.begin(), to_replace.end(), [](const auto &a, const auto &b) {
            const auto &slot_a = a.second;
            const auto &slot_b = b.second;
            return slot_a.parent < slot_b.parent || (slot_a.parent == slot_b.parent && slot_a.offset < slot_b.offset);
        });

        ptrdiff_t added_offset = 0;
        node *prev_parent = nullptr;
        acul::vector<acul::string> erased;
        for (const auto &[name, slot] : to_replace)
        {
            if (prev_parent != slot.parent) added_offset = 0;
            if (slot.node->kind() == AHTT_NODE_KIND_INCLUDE)
            {
                erased.push_back(name);
                auto *node = static_cast<include_node *>(slot.node);
                auto path = base_path / node->path;
                if (node->mode == include_node::mode::plain)
                    append_plain_text(slot, path, p, node->pos, added_offset, io);
                else append_template(slot, p, base_path, path, added_offset, io);
            }
            else p.replace_map[name].offset += added_offset;
            prev_parent = slot.parent;
        }
        for (const auto &name : erased) p.replace_map.erase(name);
    }

    void resolve_blocks(parser &layout, parser &child_parser)
    {
        acul::vector<acul::pair<acul::string, replace_slot>> to_replace;
        to_replace.reserve(layout.replace_map.size());
        for (const auto &kv : layout.replace_map)
            if (kv.second.node->kind() == AHTT_NODE_KIND_BLOCK) to_replace.push_back(kv);

        acul::sort(to_replace.begin(), to_replace.end(), [](const auto &a, const auto &b) {
            const auto &sa = a.second, &sb = b.second;
            return sa.parent < sb.parent || (sa.parent == sb.parent && sa.offset < sb.offset);
        });

        ptrdiff_t added_offset = 0;
        node *prev_parent = nullptr;

        for (const auto &[name, slot] : to_replace)
        {
            if (prev_parent != slot.parent) added_offset = 0;

            auto &vec = (!slot.parent) ? layout.ast : static_cast<parent_node *>(slot.parent)->children;

            const ptrdiff_t pos_signed = static_cast<ptrdiff_t>(slot.offset) + added_offset;
            if (pos_signed < 0 || static_cast<size_t>(pos_signed) >= vec.size())
                throw acul::runtime_error("block replacement position out of range");
            const size_t pos = static_cast<size_t>(pos_signed);

            ACUL_ASSERT(vec[pos].get() == slot.node);
            auto *orig_block = static_cast<block_node *>(slot.node);

            auto it = child_parser.replace_map.find(name);
            node_list final_children;

            if (it == child_parser.replace_map.end()) final_children = acul::move(orig_block->children);
            else
            {
                const auto &child_slot = it->second;
                ACUL_ASSERT(child_slot.node->kind() == AHTT_NODE_KIND_BLOCK);
                auto *child_block = static_cast<block_node *>(child_slot.node);

                switch (child_block->mode)
                {
                    case block_node::mode::replace:
                    {
                        final_children = acul::move(child_block->children);
                        break;
                    }
                    case block_node::mode::prepend:
                    {
                        final_children.reserve(child_block->children.size() + orig_block->children.size());
                        for (auto &n : child_block->children) final_children.push_back(acul::move(n));
                        for (auto &n : orig_block->children) final_children.push_back(acul::move(n));
                        break;
                    }
                    case block_node::mode::append:
                    {
                        final_children.reserve(child_block->children.size() + orig_block->children.size());
                        for (auto &n : orig_block->children) final_children.push_back(acul::move(n));
                        for (auto &n : child_block->children) final_children.push_back(acul::move(n));
                        break;
                    }
                    default:
                        throw acul::runtime_error("unknown block_node mode");
                }
            }

            const size_t N = final_children.size();

            if (N == 0)
            {
                vec.erase(vec.begin() + pos);
                added_offset -= 1;
            }
            else
            {
                vec.insert(vec.begin() + pos, acul::make_move_iterator(final_children.begin()),
                           acul::make_move_iterator(final_children.end()));
                vec.erase(vec.begin() + (pos + N));
                added_offset += static_cast<ptrdiff_t>(N) - 1;
            }

            prev_parent = slot.parent;
        }
    }

    void linker::link(const acul::path &base_path, io_info &io)
    {
        resolve_includes(_template, base_path, io);
        if (!_template.extends) return;
        auto extend_path = base_path / _template.extends->path;
        parser extend_parser;
        load_template(extend_path, extend_parser, io);
        resolve_includes(extend_parser, base_path, io);
        resolve_blocks(extend_parser, _template);
        _template.ast = acul::move(extend_parser.ast);
        _template.replace_map.clear();
    }

} // namespace ahtt