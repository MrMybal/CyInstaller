---
id: manifest-fields
title: cyinstaller.json fields
description: Field types and structural constraints.
section: Reference
order: 210
revision: 3
parent: manifest
---

## Reading the field tables {#fields}

This reference follows `schema/cyinstaller.schema.json` in the source distribution. A required field is required within its containing object, not necessarily at the root. `$defs` names reusable shapes. JSON keywords in constraints retain their schema spelling. Cross-field rules and runtime semantics are described in the [parent guide](doc:manifest). Validation with the engine remains necessary.

## `root` {#fields-0}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `$schema` | `string` | no | — |
| `schema_version` | `any` | yes | `{"const":1}` |
| `app` | `object` | yes | `{"additionalProperties":false,"required":["id","name","publisher"]}` |
| `source` | `object` | yes | `{"required":["github"]}` |
| `platforms` | `object` | yes | `{"additionalProperties":false}` |
| `linux_packages` | `object` | no | `{"additionalProperties":false}` |
| `portable` | `object` | no | `{"additionalProperties":false}` |
| `install` | `object` | no | `{"additionalProperties":false}` |
| `paths` | `object` | no | `{"additionalProperties":false}` |
| `files` | `object` | no | `{"additionalProperties":false}` |
| `components` | `array` | no | — |
| `options` | `array` | no | — |
| `option_pages` | `array` | no | — |
| `prerequisites` | `array` | no | — |
| `integration` | `object` | no | `{"additionalProperties":false}` |
| `processes` | `object` | no | `{"additionalProperties":false}` |
| `hooks` | `object` | no | `{"additionalProperties":false}` |
| `legacy` | `object` | no | `{"additionalProperties":false}` |
| `update` | `object` | no | `{"additionalProperties":false}` |
| `signing` | `object` | yes | `{"additionalProperties":false}` |

## `root.app` {#fields-1}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `id` | `string` | yes | `{"pattern":"^[a-z0-9][a-z0-9.-]{1,62}[a-z0-9]$","minLength":3,"maxLength":64}` |
| `name` | `#/$defs/fileNameSafe` | yes | — |
| `file_name` | `#/$defs/fileNameSafe` | no | — |
| `publisher` | `#/$defs/fileNameSafe` | yes | — |
| `description` | `#/$defs/text` | no | — |
| `homepage` | `string` | no | — |
| `icon` | `string` | no | — |
| `banner` | `string` | no | — |
| `license` | `string` | no | — |

## `root.source` {#fields-2}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `github` | `string` | yes | `{"pattern":"^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$"}` |

## `root.platforms` {#fields-3}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `linux` | `object` | no | `{"additionalProperties":false,"required":["main_executable"]}` |
| `windows` | `object` | no | `{"additionalProperties":false,"required":["main_executable"]}` |

## `root.platforms.linux` {#fields-4}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `archs` | `array` | no | `{"uniqueItems":true,"default":["x64"]}` |
| `min_os` | `string` | no | — |
| `main_executable` | `string` | yes | — |

## `root.platforms.windows` {#fields-5}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `archs` | `array` | no | `{"uniqueItems":true,"default":["x64"]}` |
| `min_os` | `string` | no | `{"pattern":"^\\d+(\\.\\d+){0,3}$"}` |
| `main_executable` | `string` | yes | — |

## `root.linux_packages` {#fields-40}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `run` | `boolean` | no | `{"default":true}` |
| `deb` | `object` | no | `{"additionalProperties":false}` |

## `root.linux_packages.deb` {#fields-41}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `enabled` | `boolean` | no | `{"default":false}` |
| `package` | `string` | no | — |
| `maintainer` | `string` | no | `{"pattern":"^[^\\r\\n\\u0000]*$"}` |
| `depends` | `string` | no | `{"pattern":"^[^\\r\\n\\u0000]*$"}` |
| `section` | `string` | no | `{"default":"utils","pattern":"^[^\\r\\n\\u0000]*$"}` |
| `apt` | `object` | no | `{"additionalProperties":false}` |

## `root.linux_packages.deb.apt` {#fields-42}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `enabled` | `boolean` | no | `{"default":false}` |
| `uri` | `string` | no | `{"pattern":"^$\|^https://[^\\s@?#]+$"}` |
| `suite` | `string` | no | `{"default":"stable"}` |
| `components` | `array` | no | — |
| `key_file` | `string` | no | `{"pattern":"^$\|^(?!/)(?![A-Za-z]:)(?!.*(?:^\|/)\\.\\.(?:/\|$))[^\\\\\\u0000]+$"}` |

## `root.portable` {#fields-6}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `windows` | `boolean` | no | `{"default":false}` |
| `linux` | `boolean` | no | `{"default":false}` |
| `config` | `string` | no | `{"minLength":1,"default":"UserData/config"}` |
| `data` | `string` | no | `{"minLength":1,"default":"UserData/data"}` |
| `cache` | `string` | no | `{"minLength":1,"default":"UserData/cache"}` |
| `logs` | `string` | no | `{"minLength":1,"default":"UserData/logs"}` |
| `preserve` | `array` | no | `{"uniqueItems":true}` |

## `root.install` {#fields-7}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `scopes` | `array` | no | `{"minItems":1,"uniqueItems":true,"default":["user"]}` |
| `default_scope` | `#/$defs/scope` | no | — |
| `default_dir` | `string / object` | no | `{"default":{"user":"{programs}/{app.name}","machine":"{programfiles}/{app.name}"}}` |
| `allow_custom_dir` | `boolean` | no | `{"default":true}` |
| `launch_after_install` | `boolean` | no | `{"default":true}` |

## `root.install.default_dir/oneOf/2` {#fields-8}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `user` | `string` | no | — |
| `machine` | `string` | no | — |

## `root.paths` {#fields-9}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `config` | `string` | no | `{"default":"{appdata}/{app.publisher}/{app.name}"}` |
| `data` | `string` | no | `{"default":"{localappdata}/{app.publisher}/{app.name}/data"}` |
| `cache` | `string` | no | `{"default":"{localappdata}/{app.publisher}/{app.name}/cache"}` |
| `logs` | `string` | no | `{"default":"{localappdata}/{app.publisher}/{app.name}/logs"}` |
| `extra` | `array` | no | — |

## `root.paths.extra[]` {#fields-10}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `path` | `string` | yes | — |
| `category` | `any` | yes | `{"enum":["config","data","cache","logs","user_files"]}` |

## `root.files` {#fields-11}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `mutable` | `#/$defs/globs` | no | — |
| `exclude` | `#/$defs/globs` | no | — |

## `root.components[]` {#fields-12}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `id` | `string` | yes | `{"minLength":1}` |
| `label` | `#/$defs/text` | no | — |
| `description` | `#/$defs/text` | no | — |
| `required` | `boolean` | no | `{"default":false}` |
| `default` | `boolean` | no | `{"default":true}` |
| `files` | `#/$defs/globs` | yes | `{"minItems":1}` |

## `root.option_pages[]` {#fields-13}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `id` | `string` | yes | — |
| `title` | `#/$defs/text` | no | — |
| `description` | `#/$defs/text` | no | — |
| `collapsed` | `boolean` | no | `{"default":false}` |

## `root.prerequisites[]` {#fields-14}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `id` | `string` | yes | — |
| `min_version` | `string` | no | `{"pattern":"^\\d+(\\.\\d+){0,3}$"}` |
| `arch` | `any` | no | `{"enum":["x64","x86","arm64"]}` |
| `required` | `boolean` | no | `{"default":true}` |
| `reason` | `#/$defs/text` | no | — |
| `when` | `#/$defs/condition` | no | — |
| `option` | `string` | no | — |
| `definition` | `object` | no | — |

## `root.prerequisites[].definition` {#fields-15}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `name` | `#/$defs/text` | no | — |
| `detect` | `array` | no | — |
| `source` | `object` | no | `{"required":["type"]}` |
| `verify` | `object` | no | — |
| `install` | `object` | no | — |

## `root.integration` {#fields-16}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `shortcuts` | `array` | no | — |
| `file_associations` | `array` | no | — |
| `url_protocols` | `array` | no | — |
| `path_env` | `#/$defs/pathEnv / array` | no | — |
| `registry` | `array` | no | — |

## `root.integration.shortcuts[]` {#fields-17}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `location` | `any` | yes | `{"enum":["start_menu","desktop","startup"]}` |
| `name` | `string` | yes | — |
| `target` | `string` | yes | — |
| `args` | `string` | no | — |
| `icon` | `string` | no | — |
| `working_dir` | `string` | no | — |
| `description` | `string` | no | — |
| `option` | `string` | no | — |
| `when` | `#/$defs/condition` | no | — |

## `root.integration.file_associations[]` {#fields-18}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `extension` | `string` | yes | `{"pattern":"^\\.[A-Za-z0-9_\\-]{1,32}$"}` |
| `prog_id` | `string` | yes | `{"pattern":"^[A-Za-z][A-Za-z0-9_.]{0,38}$"}` |
| `description` | `string` | no | — |
| `icon` | `string` | no | — |
| `command` | `string` | yes | — |
| `option` | `string` | no | `{"default":"associate_files"}` |
| `when` | `#/$defs/condition` | no | — |

## `root.integration.url_protocols[]` {#fields-19}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `scheme` | `string` | yes | `{"pattern":"^[a-z][a-z0-9+.\\-]{1,31}$"}` |
| `command` | `string` | yes | — |
| `description` | `string` | no | — |
| `option` | `string` | no | — |
| `when` | `#/$defs/condition` | no | — |

## `root.integration.registry[]` {#fields-20}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `key` | `string` | yes | `{"pattern":"^[Ss][Oo][Ff][Tt][Ww][Aa][Rr][Ee]/[^\\\\]*$"}` |
| `values` | `object` | no | — |
| `option` | `string` | no | — |
| `when` | `#/$defs/condition` | no | — |

## `root.processes` {#fields-21}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `close_strategy` | `any` | no | `{"enum":["ask","graceful","force"],"default":"ask"}` |
| `graceful_timeout_s` | `integer` | no | `{"minimum":0,"default":10}` |
| `extra_names` | `array` | no | — |

## `root.hooks` {#fields-22}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `pre_install` | `#/$defs/hook` | no | — |
| `post_install` | `#/$defs/hook` | no | — |
| `pre_update` | `#/$defs/hook` | no | — |
| `post_update` | `#/$defs/hook` | no | — |
| `post_repair` | `#/$defs/hook` | no | — |
| `post_modify` | `#/$defs/hook` | no | — |
| `pre_uninstall` | `#/$defs/hook` | no | — |
| `post_uninstall` | `#/$defs/hook` | no | — |

## `root.legacy` {#fields-23}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `detect` | `array` | no | — |
| `actions` | `array` | no | — |

## `root.legacy.detect[]` {#fields-24}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `type` | `any` | yes | `{"enum":["registry_key","registry_value","path"]}` |
| `key` | `string` | no | — |
| `name` | `string` | no | — |
| `equals` | `any` | no | — |
| `path` | `string` | no | — |

## `root.legacy.actions[]` {#fields-25}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `type` | `any` | yes | `{"enum":["run_uninstaller","migrate","delete_path","delete_registry","delete_shortcut","hook"]}` |
| `from_registry` | `string` | no | — |
| `path` | `string` | no | — |
| `args` | `array` | no | — |
| `timeout_s` | `integer` | no | `{"minimum":1,"default":120}` |
| `from` | `string` | no | — |
| `to` | `string` | no | — |
| `mode` | `any` | no | `{"enum":["move_if_target_empty","merge_keep_target","merge_overwrite"],"default":"move_if_target_empty"}` |
| `key` | `string` | no | — |
| `run` | `string` | no | — |
| `elevated` | `boolean` | no | `{"default":false}` |
| `on_failure` | `any` | no | `{"enum":["warn","abort"],"default":"warn"}` |

## `root.update` {#fields-26}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `channels` | `array` | no | `{"minItems":1,"default":["stable"]}` |
| `default_channel` | `string` | no | `{"default":"stable"}` |
| `check_interval_hours` | `integer` | no | `{"minimum":0,"default":24}` |
| `auto_download` | `boolean` | no | `{"default":true}` |
| `confirm_startup` | `boolean` | no | `{"default":false}` |
| `confirm_attempts` | `integer` | no | `{"minimum":1,"maximum":20,"default":3}` |

## `root.signing` {#fields-27}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `mode` | `any` | no | `{"enum":["ed25519","root","sigstore","cosign","github"],"default":"ed25519"}` |
| `publisher_key` | `string` | no | `{"pattern":"^ed25519:[A-Za-z0-9+/]{43}=$"}` |
| `root_key` | `string` | no | `{"pattern":"^ed25519:[A-Za-z0-9+/]{43}=$"}` |
| `cosign_public_key` | `string` | no | `{"maxLength":32768,"pattern":"^-----BEGIN PUBLIC KEY-----[\\s\\S]*-----END PUBLIC KEY-----\\s*$"}` |
| `certificate_identity` | `string` | no | `{"minLength":1,"pattern":"^[^\\r\\n\\u0000*]+$"}` |
| `certificate_oidc_issuer` | `string` | no | `{"pattern":"^https://[^/@?#\\s]+(?:/[^?#\\s]*)?$"}` |
| `authenticode_publisher` | `string` | no | — |

## `$defs.fileNameSafe` {#fields-28}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `value` | `string` | no | `{"type":"string","minLength":1,"pattern":"^[^\\\\/:*?\"<>\|]+$"}` |

## `$defs.scope` {#fields-29}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `value` | `any` | no | `{"enum":["user","machine"]}` |

## `$defs.globs` {#fields-30}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `value` | `array` | no | `{"type":"array","items":{"type":"string","pattern":"^[^/\\\\:<>\"\|][^\\\\:<>\"\|]*$"}}` |

## `$defs.condition/oneOf/1` {#fields-31}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `option` | `string` | yes | — |
| `equals` | `any` | no | — |
| `in` | `array` | no | — |

## `$defs.condition/oneOf/2` {#fields-32}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `all` | `array` | yes | — |

## `$defs.condition/oneOf/3` {#fields-33}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `any` | `array` | yes | — |

## `$defs.condition/oneOf/4` {#fields-34}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `not` | `#/$defs/condition` | yes | — |

## `$defs.condition` {#fields-35}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `value` | `object` | no | `{"type":"object","oneOf":[{"required":["option"],"anyOf":[{"required":["equals"]},{"required":["in"]}],"properties":{"option":{"type":"string"},"equals":{},"in":{"type":"array"}}},{"required":["all"],"properties":{"all":{"type":"array","items":{"$ref":"#/$defs/condition"}}}},{"required":["any"],"properties":{"any":{"type":"array","items":{"$ref":"#/$defs/condition"}}}},{"required":["not"],"properties":{"not":{"$ref":"#/$defs/condition"}}}]}` |

## `$defs.pathEnv` {#fields-36}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `dirs` | `array` | yes | `{"minItems":1}` |
| `option` | `string` | no | `{"default":"add_to_path"}` |
| `when` | `#/$defs/condition` | no | — |

## `$defs.hook` {#fields-37}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `run` | `string` | yes | — |
| `args` | `array` | no | — |
| `timeout_s` | `integer` | no | `{"minimum":1,"default":60}` |
| `on_failure` | `any` | no | `{"enum":["rollback","warn","ignore","abort"],"default":"rollback"}` |
| `elevated` | `boolean` | no | `{"default":false}` |
| `hidden` | `boolean` | no | `{"default":true}` |

## `$defs.choice/oneOf/2` {#fields-38}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `value` | `string` | yes | — |
| `label` | `#/$defs/text` | no | — |

## `$defs.option` {#fields-39}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `id` | `string` | yes | `{"pattern":"^[a-z0-9_]{1,64}$"}` |
| `type` | `any` | yes | `{"enum":["bool","string","int","number","choice","multi_choice","path","text"]}` |
| `label` | `#/$defs/text` | no | — |
| `description` | `#/$defs/text` | no | — |
| `default` | `any` | yes | — |
| `page` | `string` | no | `{"default":"general"}` |
| `required` | `boolean` | no | `{"default":false}` |
| `modifiable` | `boolean` | no | `{"default":true}` |
| `when` | `#/$defs/condition` | no | — |
| `option` | `string` | no | — |
| `pattern` | `string` | no | — |
| `min_length` | `integer` | no | `{"minimum":0}` |
| `max_length` | `integer` | no | `{"minimum":0}` |
| `placeholder` | `string` | no | — |
| `min` | `number` | no | — |
| `max` | `number` | no | — |
| `step` | `number` | no | — |
| `choices` | `array` | no | `{"minItems":1}` |
| `display` | `any` | no | `{"enum":["radio","dropdown"]}` |
| `min_selected` | `integer` | no | `{"minimum":0}` |
| `max_selected` | `integer` | no | `{"minimum":0}` |
| `path_kind` | `any` | no | `{"enum":["directory","file"],"default":"directory"}` |
| `must_exist` | `boolean` | no | — |
| `create` | `boolean` | no | `{"default":false}` |
