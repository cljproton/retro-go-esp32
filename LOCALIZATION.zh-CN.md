本文档介绍 Retro-Go 使用的本地化机制。


# C 文件
translation.h 中保存原始英文消息及对应的译文，例如：

````c
{
    [RG_LANG_EN] = "Yes",
    [RG_LANG_FR] = "Oui",
    [RG_LANG_ES] = "Si",
},
````

如果要添加自己的语言，需要更新相应的枚举（在 rg_localization.h 中）：

````c
typedef enum
{
    RG_LANG_EN,
    RG_LANG_FR,

    RG_LANG_ES, // <-- to add spanish translation

    RG_LANG_MAX
} rg_language_t;
````


# Python 工具
`rg_locate_str.py` 是一个简单的 Python 工具，它会查找整个 Retro-Go 项目中所有以 `_("` 开头的字符串，与 `translations.h` 中的字符串比较，并把缺失的部分写入名为 missing_translation.txt 的文本文件。
