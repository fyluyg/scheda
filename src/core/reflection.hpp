//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        reflection.hpp
/// \brief       Lightweight property reflection (the foundation layer).
///
///              scheda has no Qt/moc meta-object system, so a small
///              accessor-based property table is used instead. Each model
///              class exposes a static table of
///              `prop_def` entries; XML serialisation, cloning and future
///              tooling share the same table.
///
///              Supported scalar kinds for the first milestone:
///              string, 64-bit integer, double, bool and colour.
///              Composite values (geometry, font, alignment) are handled
///              explicitly by the owning model class.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-12
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-12 | 0.1.0 | fylu | Initial version
//********************************************************************
#ifndef SCHEDA_CORE_REFLECTION_HPP_
#define SCHEDA_CORE_REFLECTION_HPP_

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace scheda {

/// Kinds of scalar value a reflection entry can address.
enum class prop_kind
{
    str,     ///< UTF-8 string
    i32,     ///< 32-bit signed integer (small integer flags)
    i64,     ///< 64-bit signed integer
    f64,     ///< double
    boolean, ///< bool
    color,   ///< RGBA colour (serialised as #RRGGBB[AA])
    enum_val, ///< integer serialised through a name table
};

/// Describes a single addressable property through type-erased member
/// accessors (member pointers), so no offsetof is needed on polymorphic
/// model classes.
struct prop_def
{
    const char *name;
    prop_kind kind;
    std::function<void *(void *)> ptr;              ///< member address (set)
    std::function<const void *(const void *)> cptr; ///< member address (get)
    const char *const *enum_names = nullptr;        ///< enum_val value -> name
    int enum_count = 0;                             ///< enum_val name count
};

/// Build a `prop_def` from a pointer-to-member.
template <typename T, typename M>
prop_def make_prop(const char *name, prop_kind kind, M T::*member)
{
    prop_def d;
    d.name = name;
    d.kind = kind;
    d.ptr = [member](void *obj) -> void * {
        return &(static_cast<T *>(obj)->*member);
    };
    d.cptr = [member](const void *obj) -> const void * {
        return &(static_cast<const T *>(obj)->*member);
    };
    return d;
}

/// Build an enum `prop_def`: the member stores an integer index, while XML
/// serialisation uses the human-readable names in `names`.
template <typename T>
prop_def make_enum_prop(const char *name, int T::*member,
                        const char *const *names, int count)
{
    prop_def d = make_prop(name, prop_kind::enum_val, member);
    d.enum_names = names;
    d.enum_count = count;
    return d;
}

/// Ordered property list for one class.
using prop_table = std::vector<prop_def>;

/// Find a property by name; returns nullptr when absent.
const prop_def *prop_find(const prop_table &table, const char *name);

/// Write a property from its string form (used by the XML reader).
/// \return true on success; false when the property is unknown or the
///         string cannot be parsed into the target kind.
bool prop_set(void *obj, const prop_table &table, const char *name,
              const string &value);

/// Read a property into its canonical string form (used by the writer).
/// \return true on success; false when the property is unknown.
bool prop_get(const void *obj, const prop_table &table, const char *name,
              string &out);

/// Format a colour as #RRGGBB or #RRGGBBAA (alpha omitted when 255).
string color_to_string(const color &c);

/// Parse a colour from #RRGGBB or #RRGGBBAA.
/// \return true on success.
bool color_from_string(const string &s, color &out);

} // namespace scheda

#endif /* SCHEDA_CORE_REFLECTION_HPP_ */
