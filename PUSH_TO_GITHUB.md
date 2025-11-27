# 推送到 GitHub 指南

项目已经初始化为 Git 仓库并创建了初始提交。现在需要推送到 GitHub。

## 方法 1：使用 HTTPS（推荐）

### 步骤 1：验证远程仓库

```bash
git remote -v
```

应该看到：
```
origin  https://github.com/anyang77/zygisk.git (fetch)
origin  https://github.com/anyang77/zygisk.git (push)
```

### 步骤 2：推送到 GitHub

```bash
git push -u origin master
```

首次推送时会要求输入 GitHub 凭证：
- **用户名**：你的 GitHub 用户名
- **密码**：你的 GitHub Personal Access Token（不是密码）

> **注意**：GitHub 已停止支持密码认证，需要使用 Personal Access Token。
> 获取方式：GitHub Settings → Developer settings → Personal access tokens → Generate new token

## 方法 2：使用 SSH（更安全）

### 步骤 1：生成 SSH 密钥（如果还没有）

```bash
ssh-keygen -t ed25519 -C "your.email@example.com"
```

### 步骤 2：添加 SSH 密钥到 GitHub

1. 复制公钥内容：`cat ~/.ssh/id_ed25519.pub`
2. 在 GitHub Settings → SSH and GPG keys → New SSH key 中粘贴

### 步骤 3：修改远程仓库地址

```bash
git remote set-url origin git@github.com:anyang77/zygisk.git
```

### 步骤 4：推送

```bash
git push -u origin master
```

## 方法 3：使用 GitHub Desktop（图形界面）

1. 下载并安装 GitHub Desktop
2. 打开项目文件夹
3. 点击 "Publish repository"
4. 选择 "anyang77/zygisk" 作为目标仓库
5. 点击 "Publish Repository"

## 推送后的验证

推送成功后，访问 https://github.com/anyang77/zygisk 验证：

- ✅ 所有文件都已上传
- ✅ README.md 在主页显示
- ✅ 提交历史可见
- ✅ GitHub Actions 工作流已配置

## 常见问题

### Q: 推送时出现 "fatal: unable to access"

A: 这通常是网络问题或认证问题。尝试：
```bash
git config --global http.sslVerify false
git push -u origin master
```

### Q: 如何更新已推送的代码？

A: 修改文件后：
```bash
git add .
git commit -m "描述你的更改"
git push
```

### Q: 如何删除错误的提交？

A: 如果还没推送：
```bash
git reset --soft HEAD~1
```

如果已推送：
```bash
git revert HEAD
git push
```

## 下一步

推送成功后，你可以：

1. **添加 README 徽章**：在 README.md 中添加 GitHub Stars 徽章
2. **配置 GitHub Pages**：在 Settings 中启用 GitHub Pages
3. **添加 Topics**：在 Settings 中添加相关 topics（zygisk, hook, android 等）
4. **启用 Discussions**：在 Settings 中启用讨论功能
5. **创建 Release**：在 Releases 中创建版本发布

## 获取 Personal Access Token

1. 访问 https://github.com/settings/tokens
2. 点击 "Generate new token"
3. 选择 "Generate new token (classic)"
4. 勾选以下权限：
   - `repo` - 完整的仓库访问权限
   - `workflow` - 更新 GitHub Actions 工作流
5. 点击 "Generate token"
6. 复制 token（只会显示一次！）
7. 在推送时使用这个 token 作为密码

## 推送命令速查

```bash
# 查看状态
git status

# 查看提交历史
git log --oneline

# 查看远程仓库
git remote -v

# 推送到 GitHub
git push -u origin master

# 后续推送
git push
```

祝你开源顺利！🚀

