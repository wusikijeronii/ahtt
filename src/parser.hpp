#pragma once

#include <acul/hash/hashmap.hpp>
#include <acul/io/path.hpp>
#include <acul/memory/unique_ptr.hpp>
#include <acul/string/string_view_pool.hpp>
#include <acul/string/utils.hpp>
#include <acul/vector.hpp>

#define AHTT_NODE_KIND_TEXT       1
#define AHTT_NODE_KIND_TEXT_GROUP 2
#define AHTT_NODE_KIND_CODE       3
#define AHTT_NODE_KIND_EXPR       4
#define AHTT_NODE_KIND_HTML       5
#define AHTT_NODE_KIND_EXTENDS    6
#define AHTT_NODE_KIND_INCLUDE    7
#define AHTT_NODE_KIND_BLOCK      8
#define AHTT_NODE_KIND_MIXIN_DECL 9
#define AHTT_NODE_KIND_MIXIN_CALL 10
#define AHTT_NODE_KIND_EXTERNAL   11

namespace ahtt
{
    // -------------------- Pos --------------------
    struct pos
    {
        int line = 1, col = 1;
    };

    // -------------------- Tokens --------------------
    struct token
    {
        enum kind
        {
            line,
            indent,
            dedent,
            eof,
            blank
        } kind;
        acul::string_view sv; // only for line
        struct pos pos{};
        int level = 0;
    };

    struct node
    {
        struct pos pos;

        virtual ~node() = default;
        virtual int kind() const = 0;
        virtual acul::unique_ptr<node> clone() const = 0;
    };

    using node_uptr = acul::unique_ptr<node>;
    using node_list = acul::vector<node_uptr>;

    struct parent_node : node
    {
        node_list children;
    };

    struct html_node : parent_node
    {
        acul::string head;
        virtual int kind() const override { return AHTT_NODE_KIND_HTML; }

        acul::unique_ptr<node> clone() const override
        {
            auto p = acul::make_unique<html_node>();
            p->head = head;
            p->pos = pos;
            for (auto &ch : children) p->children.push_back(ch->clone());
            return p;
        }
    };

    struct code_node : parent_node
    {
        acul::string code;

        virtual int kind() const override { return AHTT_NODE_KIND_CODE; }

        acul::unique_ptr<node> clone() const override
        {
            auto p = acul::make_unique<code_node>();
            p->code = code;
            p->pos = pos;
            for (auto &ch : children) p->children.push_back(ch->clone());
            return p;
        }
    };

    struct block_node : parent_node
    {
        enum mode
        {
            replace,
            append,
            prepend
        } mode = replace;
        acul::string name;

        virtual int kind() const override { return AHTT_NODE_KIND_BLOCK; }

        acul::unique_ptr<node> clone() const override
        {
            auto p = acul::make_unique<block_node>();
            p->mode = mode;
            p->name = name;
            p->pos = pos;
            for (auto &ch : children) p->children.push_back(ch->clone());
            return p;
        }
    };

    struct include_node : node
    {
        acul::string path;
        enum class mode
        {
            at,
            plain
        } mode;

        virtual int kind() const override { return AHTT_NODE_KIND_INCLUDE; }

        virtual acul::unique_ptr<node> clone() const override { return acul::make_unique<include_node>(*this); }
    };

    struct mixin_decl_node : parent_node
    {
        acul::string name;
        acul::vector<acul::string> args;
        bool has_block = false;

        virtual int kind() const override { return AHTT_NODE_KIND_MIXIN_DECL; }

        acul::unique_ptr<node> clone() const override
        {
            auto p = acul::make_unique<mixin_decl_node>();
            p->name = name;
            p->pos = pos;
            for (auto &ch : children) p->children.push_back(ch->clone());
            return p;
        }
    };

    struct mixin_call_node : mixin_decl_node
    {
        virtual int kind() const override { return AHTT_NODE_KIND_MIXIN_CALL; }
    };

    struct text_node : node
    {
        acul::string text;
        virtual int kind() const override { return AHTT_NODE_KIND_TEXT; }
        acul::unique_ptr<node> clone() const override { return acul::make_unique<text_node>(*this); }
    };

    struct text_group_node : node
    {
        acul::vector<acul::unique_ptr<text_node>> text_nodes;
        virtual int kind() const override { return AHTT_NODE_KIND_TEXT_GROUP; }

        acul::unique_ptr<node> clone() const override
        {
            auto p = acul::make_unique<text_group_node>();
            p->pos = pos;
            for (const auto &ch : text_nodes) p->text_nodes.push_back(acul::make_unique<text_node>(*ch));
            return p;
        }
    };

    struct expr_node : node
    {
        acul::string expr;
        virtual int kind() const override { return AHTT_NODE_KIND_EXPR; }
        acul::unique_ptr<node> clone() const override { return acul::make_unique<expr_node>(*this); }
    };

    struct extends_node : node
    {
        acul::string path;
        virtual int kind() const override { return AHTT_NODE_KIND_EXTENDS; }
        acul::unique_ptr<node> clone() const override { return acul::make_unique<extends_node>(*this); }
    };

    struct external_node : parent_node
    {
        bool is_struct;

        virtual int kind() const override { return AHTT_NODE_KIND_EXTERNAL; }

        virtual acul::unique_ptr<node> clone() const override
        {
            auto p = acul::make_unique<external_node>();
            p->pos = pos;
            for (auto &ch : children) p->children.push_back(ch->clone());
            return p;
        }
    };

    struct replace_slot
    {
        struct node *node;
        struct node *parent = nullptr;
        size_t offset = 0;
    };

    // -------------------- Parser --------------------
    struct parser
    {
        extends_node *extends = nullptr;
        acul::hashmap<acul::string, replace_slot> replace_map;
        node_list ast;
        acul::vector<token> ts;

        void parse();

    private:
        size_t _pos = 0;
        bool at(enum token::kind k) const { return ts[_pos].kind == k; }
        const token &current() const { return ts[_pos]; }
        const token &next() { return ts[_pos++]; }

        acul::unique_ptr<text_group_node> collect_text_nodes();
        node_uptr parse_line(node *parent, size_t parent_next_index, bool is_anonymous_allowed = false);
        node_uptr parse_html_node(const acul::string &s, const token &t, bool is_anonymous_allowed);

        void parse_children(parent_node *node, bool is_anonymous_allowed);
    };

    acul::vector<token> lex_with_indents(const acul::string_view_pool<char> &pool);

    struct file_info
    {
        acul::path path;
        size_t file_size;
    };

    using io_info = acul::vector<file_info>;
} // namespace ahtt