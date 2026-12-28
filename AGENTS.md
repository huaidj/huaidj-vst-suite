# HuaiDJ / Codex PR 审查指南

## Code Review Rules

### Findings / 审查反馈

- 仅报告本次变更新引入、能明确说明影响的高优先级问题。用中文指出变更位置、触发条件、实际后果和最小修复或验证方法。保留原始代码标识符。
- Focus on actionable P0/P1 regressions. Avoid style-only findings, duplicate reports and speculative failures. Identify unverified host behavior explicitly. Never claim a test ran without evidence.

### VST3 and DSP / 音频处理与宿主兼容

- Trace changes shared by MASHER_MODE 0–4 across all affected effects. Check buffer bounds, channel layouts, variable block sizes, sample-rate changes, seeks and missing transport data.
- Flag callback paths that introduce blocking locks, heap allocation, file I/O or unsafe UI access. Identify the path from the audio callback and the resulting dropout or crash risk.
- Check feedback and modulation for non-finite samples, unstable gain and discontinuities during automation, reset or bypass. Check latency reporting and isolation between simultaneous instances.
- Compare parameter IDs, ranges, defaults, plug-in identifiers and serialized state against the base branch. Flag silent changes to saved sessions or automation without a compatible migration.
- Look for coverage in the relevant offline DSP regressions. Distinguish CTest results from plug-in loading, state recall, GUI and listening tests in a real host.
