# AGENTS

## 版本号规则
禁止从记忆中写入任何 GitHub Action、Docker 镜像、运行时或库的版本号。
在写入或修改 workflow、Dockerfile、manifest 之前，必须运行：
freshpin resolve gha:actions/checkout --format agent
并以返回的版本为准。
