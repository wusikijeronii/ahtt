#include "parser.hpp"
#include <acul/io/fs/path.hpp>

namespace ahtt
{
    acul::vector<token> lex_with_indents(const acul::string_view_pool<char> &pool)
    {
        acul::vector<token> out;
        out.reserve(pool.size());
        acul::vector<int> stack{0};
        int line_no = 1;

        for (const auto ln : pool)
        {
            int sp = 0;
            const char *p = ln.data();
            const char *end = ln.data() + ln.size();
            while (p < end && *p == ' ')
            {
                ++sp;
                ++p;
            }

            size_t content_len = static_cast<size_t>(end - p);
            bool blank = (content_len == 0);
            if (blank) out.push_back({token::blank, {}, {line_no, 1}, (int)stack.size() - 1});
            else
            {
                while (sp < stack.back())
                {
                    stack.pop_back();
                    out.push_back({token::dedent, {}, {line_no, 1}, (int)stack.size() - 1});
                }

                if (sp > stack.back())
                {
                    stack.push_back(sp);
                    out.push_back({token::indent, {}, {line_no, 1}, (int)stack.size() - 1});
                }

                acul::string_view content(p, content_len);
                out.push_back({token::line, content, {line_no, sp + 1}, (int)stack.size() - 1});
            }

            ++line_no;
        }

        while (stack.size() > 1)
        {
            stack.pop_back();
            out.push_back({token::dedent, {}, {line_no, 1}, (int)stack.size() - 1});
        }

        out.push_back({token::eof, {}, {line_no, 1}, 0});
        return out;
    }

    acul::unique_ptr<text_group_node> parser::collect_text_nodes()
    {
        auto group = acul::make_unique<text_group_node>();
        if (at(token::line) || at(token::blank) || at(token::indent) || at(token::dedent)) group->pos = current().pos;

        int base_level = -1;
        if (at(token::line) || at(token::blank)) base_level = current().level;
        else if (at(token::indent) || at(token::dedent)) base_level = current().level;

        while (true)
        {
            if (at(token::line) || at(token::blank))
            {
                auto tn = acul::make_unique<text_node>();
                if (at(token::line))
                {
                    const token &lt = current();
                    tn->text = acul::string(lt.sv);
                    tn->pos = lt.pos;
                }
                else
                {
                    tn->text = acul::string();
                    tn->pos = current().pos;
                }
                group->text_nodes.push_back(acul::move(tn));
                next();
                continue;
            }

            if (at(token::indent))
            {
                next();
                continue;
            }

            if (at(token::dedent))
            {
                if (current().level < base_level) break;
                next();
                continue;
            }
            break;
        }

        return group;
    }

    void parser::parse_children(parent_node *node, bool is_anonymous_allowed)
    {
        next();
        while (at(token::line) || at(token::blank))
        {
            if (at(token::line))
                node->children.push_back(parse_line(node, node->children.size(), is_anonymous_allowed));
            else next();
        }
        if (!at(token::dedent))
            throw acul::runtime_error(acul::format("expected dedent after block at line: %d, col: %d",
                                                   current().pos.line, current().pos.col));
        next();
    }

    void parse_mixin(mixin_decl_node *m, const acul::string_view &name, const pos &pos)
    {
        auto start = name.find('(');
        if (start == acul::string::npos)
            throw acul::runtime_error(
                acul::format("expected '(' after mixin declaration. line %d, pos %d", pos.line, pos.col));
        auto end = name.rfind(')');
        if (end == acul::string::npos)
            throw acul::runtime_error(
                acul::format("expected ')' after mixin declaration. line %d, pos %d", pos.line, pos.col));

        acul::string args_raw{name.data() + start + 1, end - start - 1};

        m->name = acul::trim(acul::string(name.data(), start));
        m->args = acul::split(args_raw, ',');
        m->pos = pos;
    }

    static int parent_balance(acul::string_view s)
    {
        bool in_s = false, in_d = false, esc = false;
        int bal = 0;
        for (char c : s)
        {
            if (esc)
            {
                esc = false;
                continue;
            }
            if (c == '\\')
            {
                esc = true;
                continue;
            }
            if (!in_d && c == '\'') in_s = !in_s;
            else if (!in_s && c == '"') in_d = !in_d;
            else if (!in_s && !in_d)
            {
                if (c == '(') ++bal;
                else if (c == ')') --bal;
            }
        }
        return bal;
    }

    node_uptr parser::parse_html_node(const acul::string &s, const token &t, bool is_anonymous_allowed)
    {
        auto el = acul::make_unique<html_node>();
        acul::string trimmed = acul::trim_end(s);
        bool is_dot_at_end = !trimmed.empty() && trimmed.back() == '.';
        el->head = s.substr(0, is_dot_at_end ? s.size() - 1 : s.size());
        el->pos = t.pos;
        next();

        size_t sp = el->head.find(' ');
        acul::string_view html_head{el->head.c_str(), sp != acul::string::npos ? sp : el->head.size()};
        bool is_ob_found = html_head.find('(') != acul::string::npos;
        if (is_ob_found)
        {
            int bal = parent_balance(el->head);
            if (bal > 0)
            {
                int borrowed_indents = 0;

                while (bal > 0)
                {
                    if (at(token::indent))
                    {
                        ++borrowed_indents;
                        next();
                        continue;
                    }

                    if (at(token::blank))
                    {
                        next();
                        continue;
                    }

                    if (!at(token::line)) break;

                    const token &lt2 = current();
                    el->head += ' ';
                    el->head += acul::trim_start(lt2.sv);
                    bal += parent_balance(acul::string_view(lt2.sv));
                    next();
                }

                while (borrowed_indents > 0 && at(token::dedent))
                {
                    --borrowed_indents;
                    next();
                }
                if (bal > 0)
                    throw acul::runtime_error(acul::format(
                        "expected ')' to close tag attributes started at line %d, col %d", t.pos.line, t.pos.col));
            }
        }

        if (at(token::indent))
        {
            if (is_dot_at_end)
            {
                next();
                auto group = collect_text_nodes();
                el->children.push_back(acul::move(group));
                if (!at(token::dedent))
                    throw acul::runtime_error(acul::format("expected dedent after text block at line: %d, col: %d",
                                                           current().pos.line, current().pos.col));
                next();
            }
            else parse_children(el.get(), is_anonymous_allowed);
        }
        return el;
    }

    node_uptr parser::parse_line(node *parent, size_t parent_next_index, bool is_anonymous_allowed)
    {
        const token &t = current();
        acul::string s = acul::trim_start(t.sv);

        // directives
        if (acul::starts_with(s, "extends "))
        {
            auto p = acul::make_unique<extends_node>();
            extends = p.get();
            p->path = trim(s.substr(8));
            p->pos = t.pos;
            next();
            return p;
        }

        if (acul::starts_with(s, "block"))
        {
            enum block_node::mode mode = block_node::replace;
            bool is_anonymous = s.size() == 5;
            acul::string rest;
            if (!is_anonymous)
            {
                rest = trim(s.substr(6));
                is_anonymous = rest.empty();
            }

            auto b = acul::make_unique<block_node>();
            if (!is_anonymous)
            {
                if (acul::starts_with(rest, "append "))
                {
                    mode = block_node::append;
                    b->name = trim(rest.substr(7));
                }
                else if (acul::starts_with(rest, "prepend "))
                {
                    mode = block_node::prepend;
                    b->name = trim(rest.substr(8));
                }
                else b->name = rest;
                replace_map.emplace(b->name, b.get(), parent, parent_next_index);
            }
            else if (!is_anonymous_allowed)
                throw acul::runtime_error(
                    acul::format("anonymous block is not allowed at: line %d, pos %d", t.pos.line, t.pos.col));
            b->mode = mode;
            b->pos = t.pos;

            next();
            if (at(token::indent)) parse_children(b.get(), is_anonymous_allowed);
            return b;
        }

        bool is_append_starts = acul::starts_with(s, "append ");
        if (is_append_starts || acul::starts_with(s, "prepend "))
        {
            auto block = acul::make_unique<block_node>();
            block->mode = is_append_starts ? block_node::append : block_node::prepend;
            block->name = trim(s.substr(is_append_starts ? 7 : 8));
            block->pos = t.pos;
            replace_map.emplace(block->name, block.get(), parent, parent_next_index);

            next();
            if (at(token::indent)) parse_children(block.get(), is_anonymous_allowed);
            return block;
        }

        if (acul::starts_with(s, "mixin "))
        {
            auto m = acul::make_unique<mixin_decl_node>();
            acul::string_view name{s.data() + 6, s.size() - 6};
            parse_mixin(m.get(), name, t.pos);

            next();
            if (at(token::indent)) parse_children(m.get(), true);
            return m;
        }

        if (!s.empty() && s[0] == '+')
        {
            auto m = acul::make_unique<mixin_call_node>();
            acul::string_view name{s.data() + 1, s.size() - 1};
            parse_mixin(m.get(), name, t.pos);

            next();
            if (at(token::indent)) parse_children(m.get(), is_anonymous_allowed);
            return m;
        }

        // code / expr / text
        if (acul::starts_with(s, "- "))
        {
            auto c = acul::make_unique<code_node>();
            c->code = acul::string(s.substr(2));
            c->pos = t.pos;

            next();
            if (at(token::indent)) parse_children(c.get(), is_anonymous_allowed);
            return c;
        }

        if (acul::starts_with(s, "= "))
        {
            auto e = acul::make_unique<expr_node>();
            e->expr = acul::string(s.substr(2));
            e->pos = t.pos;
            next();
            return e;
        }

        if (acul::starts_with(s, "|"))
        {
            auto tnode = acul::make_unique<text_node>();
            tnode->text = trim(s.substr(1));
            tnode->pos = t.pos;
            next();
            return tnode;
        }

        if (s == ".")
        {
            next();
            if (!at(token::indent)) throw acul::runtime_error("expected indent after .");

            next();
            auto group = collect_text_nodes();
            if (!at(token::dedent))
                throw acul::runtime_error(acul::format("expected dedent after text block at line: %d col: %d",
                                                       current().pos.line, current().pos.col));
            next();

            group->pos = t.pos;
            return group;
        }

        if (acul::starts_with(s, "include "))
        {
            auto include_node = acul::make_unique<ahtt::include_node>();
            include_node->path = s.substr(8);
            include_node->pos = t.pos;
            auto ext = acul::fs::get_extension(include_node->path);
            include_node->mode = ext == ".at" ? include_node::mode::at : include_node::mode::plain;
            replace_map.emplace(include_node->path, include_node.get(), parent, parent_next_index);
            next();
            return include_node;
        }

        if (acul::starts_with(s, "external"))
        {
            auto ext = acul::make_unique<external_node>();
            ext->pos = t.pos;
            auto ext_type_def = acul::trim(s.substr(8));
            ext->is_struct = ext_type_def == "struct";

            next();
            if (at(token::indent)) parse_children(ext.get(), is_anonymous_allowed);
            return ext;
        }

        return parse_html_node(s, t, is_anonymous_allowed);
    }

    void parser::parse()
    {
        while (!at(token::eof))
        {
            if (at(token::blank))
            {
                next();
                continue;
            }

            if (at(token::indent) || at(token::dedent))
            {
                const token &t = current();
                throw acul::runtime_error(acul::format("unexpected %s at line %d, col %d",
                                                       at(token::indent) ? "indent" : "dedent", t.pos.line, t.pos.col));
            }

            if (at(token::line))
            {
                const token &t = current();
                if (t.level != 0)
                    throw acul::runtime_error(
                        acul::format("leading indentation before first content is not allowed at line %d, col %d",
                                     t.pos.line, t.pos.col));
                ast.push_back(parse_line(nullptr, ast.size()));
                continue;
            }
            break;
        }
    }

} // namespace ahtt