# 为 Retro-Go 制作主题
本文档说明什么是主题、主题的结构以及如何制作主题。

示例主题见项目的 [themes](/themes/) 目录。


## 主题结构
主题是放在 `sd:/retro-go/themes` 下的一个文件夹，包含以下文件：

````
/retro-go/themes
└── example
    ├── background.png
    ├── background_*.png
    ├── banner_*.png
    ├── logo_*.png
    ├── preview.png
    └── theme.json
````

| 名称 | 格式 | 说明 | 必需 |
|--|--|--|--|
| `theme.json` | JSON | 主题元数据（说明、作者、颜色等） | 是 |
| `preview.png` | PNG 160x120 | 主题选择器中显示的预览图 | 否 |
| `background.png` | PNG 320x240 | 启动器默认背景 | 否 |
| `background_<tab_name>.png` | PNG 320x240 | 启动器各标签页的背景 | 否 |
| `banner_<tab_name>.png` | PNG 272x24 | 启动器各标签页的横幅 | 否 |
| `logo_<tab_name>.png` | PNG 46x50 | 启动器各标签页的 logo | 否 |


### theme.json
`theme.json` 包含主题使用的颜色以及作者元数据。

所有字段都是可选的，但不建议省略单个颜色值，因为回退值可能随 retro-go 版本变化。可以省略整个小节，例如你只想重新设计启动器而不改对话框，反之亦然。

颜色采用 RGB565，可以写成整数或十六进制字符串。某些位置还接受特殊值 `transparent`。

<details>
  <summary>查看 theme.json 示例</summary>

````json
{
    "description": "Default Retro-Go Theme",
    "website": "https://github.com/ducalex/retro-go/",
    "author": "ducalex",
    "dialog": {
        "__comment": "This section contains global dialog colors",
        "background": "0x0010",
        "foreground": "0xFFFF",
        "border": "0x6B4D",
        "header": "0xFFFF",
        "scrollbar": "0xFFFF",
        "shadow": "none",
        "item_standard": "0xFFFF",
        "item_disabled": "0x8410",
        "item_message": "0xBDF7"
    },
    "launcher_1": {
        "__comment": "This section contains launcher colors variant 1",
        "background": "0x0000",
        "foreground": "0xFFDE",
        "list_standard_bg": "transparent",
        "list_standard_fg": "0x8410",
        "list_selected_bg": "transparent",
        "list_selected_fg": "0xFFFF"
    },
    "launcher_2": {
        "__comment": "This section contains launcher colors variant 2",
        "background": "0x0000",
        "foreground": "0xFFDE",
        "list_standard_bg": "transparent",
        "list_standard_fg": "0x8410",
        "list_selected_bg": "transparent",
        "list_selected_fg": "0x07E0"
    },
    "launcher_3": {
        "__comment": "This section contains launcher colors variant 3",
        "background": "0x0000",
        "foreground": "0xFFDE",
        "list_standard_bg": "transparent",
        "list_standard_fg": "0x8410",
        "list_selected_bg": "0xFFFF",
        "list_selected_fg": "0x0000"
    },
    "launcher_4": {
        "__comment": "This section contains launcher colors variant 4",
        "background": "0x0000",
        "foreground": "0xFFDE",
        "list_standard_bg": "transparent",
        "list_standard_fg": "0xAD55",
        "list_selected_bg": "0xFFFF",
        "list_selected_fg": "0x0000"
    }
}
````
</details>


### 图片
建议尽量减小图片文件体积，以保证加载速度。保存 PNG 时使用尽可能低的位深即可。[pngquant](https://pngquant.org/) 这类工具也能帮上忙。

某些情况下，品红色（rgb(255, 0, 255) / 0xF81F）被用作透明色。
