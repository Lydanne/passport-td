---
name: passport-publish
description: 先通过 GitHub Releases 发布 AI Passport 应用，再用同一份已校验的合并固件提交 FoloToy 社区。适用于双平台发布或用户明确调用 passport-publish 的请求。
---

<p align="right"><strong>简体中文</strong> · <a href="SKILL.md">English</a></p>

# 发布 AI Passport 应用

按已经授权的顺序执行。先在 GitHub 发布目标源码和固件，再将 GitHub 上公开下载的同一份固件提交 AI Passport 社区。两个平台使用相同的固件字节。

## 确定发布目标

- 阅读 `AGENTS.md` 和应用 README，检查 Git 工作区。根据用户请求和现有远端确认目标源码提交、应用名、GitHub 仓库和分支。使用 fork 时核实仓库属于创作者。保留无关改动。
- 查询已有标签和 Release。遵循项目版本约定，例如 `v0.2.0-passport-td`。仅在标签指向目标提交时续接已有 Release。用户只要求一个平台时，按该平台的发布流程执行。
- 复用已经覆盖当前操作的授权。仓库、范围或平台授权确实缺失时再询问。刷机单独处理。

## 先发布 GitHub Release

1. 遵循仓库的[发布流程](../../docs/development/ci/CI-build-and-release.zh_CN.md)。核对上一版以来的改动，准备所需的中英文变更记录和发布说明，并用 `passport-build` 运行适用的验证。交付可从 `0x0` 安装的合并固件 `FoloToy-AI-Passport-full.bin`。
2. 将已授权的提交和标签发布到创作者仓库。跟进同一标签和同一提交的构建与发布任务。如果标签没有触发任务且仓库支持手动运行，从同一标签发起构建。获准手动发布时，选用 `tools/archive_firmware.py` 校验过并匹配目标源码与构建配置的合并固件。上传前核对已有附件。
3. 回读公开 Release 并下载合并固件。将它的 SHA-256 与独立验证过的参考固件比较。本仓库使用 Actions 时，从成功发布该标签和提交的同一次构建下载产物。手动上传时，使用已校验的本地归档。同一源码重新构建的哈希可能不同，先查清差异再提交 FoloToy。

校验脚本使用 GitHub Release 元数据及本地文件。将 `release_repo` 设为创作者的 `owner/repo`，将 `release_tag` 设为已核对的标签，将 `publish_skill` 设为本技能目录。两个文件放在不同位置。使用仓库自带工作流时，核对提交和运行结论后执行 `gh run download "$release_run" --repo "$release_repo" --name "passport-$release_tag" --dir verified`。

```bash
gh api "repos/$release_repo/releases/tags/$release_tag" > release.json
gh release download "$release_tag" --repo "$release_repo" \
  --pattern FoloToy-AI-Passport-full.bin --dir release-download
python3 "$publish_skill/scripts/verify_release_asset.py" \
  --repo "$release_repo" --tag "$release_tag" --metadata release.json \
  --asset release-download/FoloToy-AI-Passport-full.bin \
  --reference verified/FoloToy-AI-Passport-full.bin
```

## 再提交 FoloToy 社区

1. 按[社区发布流程](../../docs/development/release/publish-to-community.zh_CN.md)加载官方发布助手。本流程的发布目标为 `https://ai-passport.folotoy.cn`。上传上一步核对过的 GitHub 下载固件，并填写公开的 GitHub 仓库页作为源码链接。
2. 准备中英文标题、简介和独立的操作说明，根据应用实际行为和按键撰写。更新玩法时，与上一公开版本对比并单独撰写更新说明。选择严格竖版 `3:4` 的封面及合适的配图。逐张打开最终上传的图片，检查画面和示例数据，再用官方助手校验并生成预览。
3. 按官方助手的账号授权与确认流程操作。一次性授权只用于指定的新建或更新。浏览器模式由创作者在官网完成账号授权。提交前展示已准备好的预览，并按覆盖该内容的批准执行。密码与凭证保留在官方授权流程中，避免出现在消息、命令参数、仓库文件和日志里。
4. 提交前核对账号的已有作品及提交记录，按归属、ID 和源码地址匹配。该版本已提交时复用已有回执。有待审核版本或目标不明确时先解决，再提交。提交后回读作品和版本状态。服务端响应不明确时，先查询已有提交，再按官方助手的重试规则处理。

## 汇报与续接

交付 GitHub 标签、Release 链接、固件 SHA-256 和验证结果。报告 FoloToy 作品及版本 ID、已核实的状态，以及适用的管理页或公开页链接。平台返回 `pending` 时写「已提交审核」。账号授权待完成时，交付已准备的预览和官网授权页。恢复提交时复用已经核对的 GitHub Release。
