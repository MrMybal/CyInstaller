---
id: manifest-fields
title: Champs de cyinstaller.json
description: Types des champs et contraintes de structure.
section: Référence
order: 210
sourceRevision: 3
parent: manifest
---

## Lire les tableaux de champs {#fields}

Cette référence suit `schema/cyinstaller.schema.json` dans les sources distribuées. Un champ obligatoire l’est dans son objet parent, pas nécessairement à la racine. `$defs` désigne des structures réutilisables. Les mots-clés JSON des contraintes gardent leur orthographe de schéma. Les règles entre champs et le comportement à l’exécution sont expliqués dans le [guide associé](doc:manifest). La validation par le moteur reste nécessaire.

## `root` {#fields-0}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `$schema` | `string` | non | — |
| `schema_version` | `any` | oui | `{"const":1}` |
| `app` | `object` | oui | `{"additionalProperties":false,"required":["id","name","publisher"]}` |
| `source` | `object` | oui | `{"required":["github"]}` |
| `platforms` | `object` | oui | `{"additionalProperties":false}` |
| `linux_packages` | `object` | non | `{"additionalProperties":false}` |
| `portable` | `object` | non | `{"additionalProperties":false}` |
| `install` | `object` | non | `{"additionalProperties":false}` |
| `paths` | `object` | non | `{"additionalProperties":false}` |
| `files` | `object` | non | `{"additionalProperties":false}` |
| `components` | `array` | non | — |
| `options` | `array` | non | — |
| `option_pages` | `array` | non | — |
| `prerequisites` | `array` | non | — |
| `integration` | `object` | non | `{"additionalProperties":false}` |
| `processes` | `object` | non | `{"additionalProperties":false}` |
| `hooks` | `object` | non | `{"additionalProperties":false}` |
| `legacy` | `object` | non | `{"additionalProperties":false}` |
| `update` | `object` | non | `{"additionalProperties":false}` |
| `signing` | `object` | oui | `{"additionalProperties":false}` |

## `root.app` {#fields-1}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `id` | `string` | oui | `{"pattern":"^[a-z0-9][a-z0-9.-]{1,62}[a-z0-9]$","minLength":3,"maxLength":64}` |
| `name` | `#/$defs/fileNameSafe` | oui | — |
| `file_name` | `#/$defs/fileNameSafe` | non | — |
| `publisher` | `#/$defs/fileNameSafe` | oui | — |
| `description` | `#/$defs/text` | non | — |
| `homepage` | `string` | non | — |
| `icon` | `string` | non | — |
| `banner` | `string` | non | — |
| `license` | `string` | non | — |

## `root.source` {#fields-2}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `github` | `string` | oui | `{"pattern":"^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$"}` |

## `root.platforms` {#fields-3}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `linux` | `object` | non | `{"additionalProperties":false,"required":["main_executable"]}` |
| `windows` | `object` | non | `{"additionalProperties":false,"required":["main_executable"]}` |

## `root.platforms.linux` {#fields-4}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `archs` | `array` | non | `{"uniqueItems":true,"default":["x64"]}` |
| `min_os` | `string` | non | — |
| `main_executable` | `string` | oui | — |

## `root.platforms.windows` {#fields-5}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `archs` | `array` | non | `{"uniqueItems":true,"default":["x64"]}` |
| `min_os` | `string` | non | `{"pattern":"^\\d+(\\.\\d+){0,3}$"}` |
| `main_executable` | `string` | oui | — |

## `root.linux_packages` {#fields-40}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `run` | `boolean` | non | `{"default":true}` |
| `deb` | `object` | non | `{"additionalProperties":false}` |

## `root.linux_packages.deb` {#fields-41}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `enabled` | `boolean` | non | `{"default":false}` |
| `package` | `string` | non | — |
| `maintainer` | `string` | non | `{"pattern":"^[^\\r\\n\\u0000]*$"}` |
| `depends` | `string` | non | `{"pattern":"^[^\\r\\n\\u0000]*$"}` |
| `section` | `string` | non | `{"default":"utils","pattern":"^[^\\r\\n\\u0000]*$"}` |
| `apt` | `object` | non | `{"additionalProperties":false}` |

## `root.linux_packages.deb.apt` {#fields-42}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `enabled` | `boolean` | non | `{"default":false}` |
| `uri` | `string` | non | `{"pattern":"^$\|^https://[^\\s@?#]+$"}` |
| `suite` | `string` | non | `{"default":"stable"}` |
| `components` | `array` | non | — |
| `key_file` | `string` | non | `{"pattern":"^$\|^(?!/)(?![A-Za-z]:)(?!.*(?:^\|/)\\.\\.(?:/\|$))[^\\\\\\u0000]+$"}` |

## `root.portable` {#fields-6}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `windows` | `boolean` | non | `{"default":false}` |
| `linux` | `boolean` | non | `{"default":false}` |
| `config` | `string` | non | `{"minLength":1,"default":"UserData/config"}` |
| `data` | `string` | non | `{"minLength":1,"default":"UserData/data"}` |
| `cache` | `string` | non | `{"minLength":1,"default":"UserData/cache"}` |
| `logs` | `string` | non | `{"minLength":1,"default":"UserData/logs"}` |
| `preserve` | `array` | non | `{"uniqueItems":true}` |

## `root.install` {#fields-7}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `scopes` | `array` | non | `{"minItems":1,"uniqueItems":true,"default":["user"]}` |
| `default_scope` | `#/$defs/scope` | non | — |
| `default_dir` | `string / object` | non | `{"default":{"user":"{programs}/{app.name}","machine":"{programfiles}/{app.name}"}}` |
| `allow_custom_dir` | `boolean` | non | `{"default":true}` |
| `launch_after_install` | `boolean` | non | `{"default":true}` |

## `root.install.default_dir/oneOf/2` {#fields-8}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `user` | `string` | non | — |
| `machine` | `string` | non | — |

## `root.paths` {#fields-9}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `config` | `string` | non | `{"default":"{appdata}/{app.publisher}/{app.name}"}` |
| `data` | `string` | non | `{"default":"{localappdata}/{app.publisher}/{app.name}/data"}` |
| `cache` | `string` | non | `{"default":"{localappdata}/{app.publisher}/{app.name}/cache"}` |
| `logs` | `string` | non | `{"default":"{localappdata}/{app.publisher}/{app.name}/logs"}` |
| `extra` | `array` | non | — |

## `root.paths.extra[]` {#fields-10}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `path` | `string` | oui | — |
| `category` | `any` | oui | `{"enum":["config","data","cache","logs","user_files"]}` |

## `root.files` {#fields-11}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `mutable` | `#/$defs/globs` | non | — |
| `exclude` | `#/$defs/globs` | non | — |

## `root.components[]` {#fields-12}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `id` | `string` | oui | `{"minLength":1}` |
| `label` | `#/$defs/text` | non | — |
| `description` | `#/$defs/text` | non | — |
| `required` | `boolean` | non | `{"default":false}` |
| `default` | `boolean` | non | `{"default":true}` |
| `files` | `#/$defs/globs` | oui | `{"minItems":1}` |

## `root.option_pages[]` {#fields-13}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `id` | `string` | oui | — |
| `title` | `#/$defs/text` | non | — |
| `description` | `#/$defs/text` | non | — |
| `collapsed` | `boolean` | non | `{"default":false}` |

## `root.prerequisites[]` {#fields-14}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `id` | `string` | oui | — |
| `min_version` | `string` | non | `{"pattern":"^\\d+(\\.\\d+){0,3}$"}` |
| `arch` | `any` | non | `{"enum":["x64","x86","arm64"]}` |
| `required` | `boolean` | non | `{"default":true}` |
| `reason` | `#/$defs/text` | non | — |
| `when` | `#/$defs/condition` | non | — |
| `option` | `string` | non | — |
| `definition` | `object` | non | — |

## `root.prerequisites[].definition` {#fields-15}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `name` | `#/$defs/text` | non | — |
| `detect` | `array` | non | — |
| `source` | `object` | non | `{"required":["type"]}` |
| `verify` | `object` | non | — |
| `install` | `object` | non | — |

## `root.integration` {#fields-16}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `shortcuts` | `array` | non | — |
| `file_associations` | `array` | non | — |
| `url_protocols` | `array` | non | — |
| `path_env` | `#/$defs/pathEnv / array` | non | — |
| `registry` | `array` | non | — |

## `root.integration.shortcuts[]` {#fields-17}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `location` | `any` | oui | `{"enum":["start_menu","desktop","startup"]}` |
| `name` | `string` | oui | — |
| `target` | `string` | oui | — |
| `args` | `string` | non | — |
| `icon` | `string` | non | — |
| `working_dir` | `string` | non | — |
| `description` | `string` | non | — |
| `option` | `string` | non | — |
| `when` | `#/$defs/condition` | non | — |

## `root.integration.file_associations[]` {#fields-18}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `extension` | `string` | oui | `{"pattern":"^\\.[A-Za-z0-9_\\-]{1,32}$"}` |
| `prog_id` | `string` | oui | `{"pattern":"^[A-Za-z][A-Za-z0-9_.]{0,38}$"}` |
| `description` | `string` | non | — |
| `icon` | `string` | non | — |
| `command` | `string` | oui | — |
| `option` | `string` | non | `{"default":"associate_files"}` |
| `when` | `#/$defs/condition` | non | — |

## `root.integration.url_protocols[]` {#fields-19}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `scheme` | `string` | oui | `{"pattern":"^[a-z][a-z0-9+.\\-]{1,31}$"}` |
| `command` | `string` | oui | — |
| `description` | `string` | non | — |
| `option` | `string` | non | — |
| `when` | `#/$defs/condition` | non | — |

## `root.integration.registry[]` {#fields-20}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `key` | `string` | oui | `{"pattern":"^[Ss][Oo][Ff][Tt][Ww][Aa][Rr][Ee]/[^\\\\]*$"}` |
| `values` | `object` | non | — |
| `option` | `string` | non | — |
| `when` | `#/$defs/condition` | non | — |

## `root.processes` {#fields-21}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `close_strategy` | `any` | non | `{"enum":["ask","graceful","force"],"default":"ask"}` |
| `graceful_timeout_s` | `integer` | non | `{"minimum":0,"default":10}` |
| `extra_names` | `array` | non | — |

## `root.hooks` {#fields-22}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `pre_install` | `#/$defs/hook` | non | — |
| `post_install` | `#/$defs/hook` | non | — |
| `pre_update` | `#/$defs/hook` | non | — |
| `post_update` | `#/$defs/hook` | non | — |
| `post_repair` | `#/$defs/hook` | non | — |
| `post_modify` | `#/$defs/hook` | non | — |
| `pre_uninstall` | `#/$defs/hook` | non | — |
| `post_uninstall` | `#/$defs/hook` | non | — |

## `root.legacy` {#fields-23}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `detect` | `array` | non | — |
| `actions` | `array` | non | — |

## `root.legacy.detect[]` {#fields-24}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `type` | `any` | oui | `{"enum":["registry_key","registry_value","path"]}` |
| `key` | `string` | non | — |
| `name` | `string` | non | — |
| `equals` | `any` | non | — |
| `path` | `string` | non | — |

## `root.legacy.actions[]` {#fields-25}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `type` | `any` | oui | `{"enum":["run_uninstaller","migrate","delete_path","delete_registry","delete_shortcut","hook"]}` |
| `from_registry` | `string` | non | — |
| `path` | `string` | non | — |
| `args` | `array` | non | — |
| `timeout_s` | `integer` | non | `{"minimum":1,"default":120}` |
| `from` | `string` | non | — |
| `to` | `string` | non | — |
| `mode` | `any` | non | `{"enum":["move_if_target_empty","merge_keep_target","merge_overwrite"],"default":"move_if_target_empty"}` |
| `key` | `string` | non | — |
| `run` | `string` | non | — |
| `elevated` | `boolean` | non | `{"default":false}` |
| `on_failure` | `any` | non | `{"enum":["warn","abort"],"default":"warn"}` |

## `root.update` {#fields-26}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `channels` | `array` | non | `{"minItems":1,"default":["stable"]}` |
| `default_channel` | `string` | non | `{"default":"stable"}` |
| `check_interval_hours` | `integer` | non | `{"minimum":0,"default":24}` |
| `auto_download` | `boolean` | non | `{"default":true}` |
| `confirm_startup` | `boolean` | non | `{"default":false}` |
| `confirm_attempts` | `integer` | non | `{"minimum":1,"maximum":20,"default":3}` |

## `root.signing` {#fields-27}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `mode` | `any` | non | `{"enum":["ed25519","root","sigstore","cosign","github"],"default":"ed25519"}` |
| `publisher_key` | `string` | non | `{"pattern":"^ed25519:[A-Za-z0-9+/]{43}=$"}` |
| `root_key` | `string` | non | `{"pattern":"^ed25519:[A-Za-z0-9+/]{43}=$"}` |
| `cosign_public_key` | `string` | non | `{"maxLength":32768,"pattern":"^-----BEGIN PUBLIC KEY-----[\\s\\S]*-----END PUBLIC KEY-----\\s*$"}` |
| `certificate_identity` | `string` | non | `{"minLength":1,"pattern":"^[^\\r\\n\\u0000*]+$"}` |
| `certificate_oidc_issuer` | `string` | non | `{"pattern":"^https://[^/@?#\\s]+(?:/[^?#\\s]*)?$"}` |
| `authenticode_publisher` | `string` | non | — |

## `$defs.fileNameSafe` {#fields-28}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `value` | `string` | non | `{"type":"string","minLength":1,"pattern":"^[^\\\\/:*?\"<>\|]+$"}` |

## `$defs.scope` {#fields-29}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `value` | `any` | non | `{"enum":["user","machine"]}` |

## `$defs.globs` {#fields-30}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `value` | `array` | non | `{"type":"array","items":{"type":"string","pattern":"^[^/\\\\:<>\"\|][^\\\\:<>\"\|]*$"}}` |

## `$defs.condition/oneOf/1` {#fields-31}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `option` | `string` | oui | — |
| `equals` | `any` | non | — |
| `in` | `array` | non | — |

## `$defs.condition/oneOf/2` {#fields-32}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `all` | `array` | oui | — |

## `$defs.condition/oneOf/3` {#fields-33}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `any` | `array` | oui | — |

## `$defs.condition/oneOf/4` {#fields-34}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `not` | `#/$defs/condition` | oui | — |

## `$defs.condition` {#fields-35}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `value` | `object` | non | `{"type":"object","oneOf":[{"required":["option"],"anyOf":[{"required":["equals"]},{"required":["in"]}],"properties":{"option":{"type":"string"},"equals":{},"in":{"type":"array"}}},{"required":["all"],"properties":{"all":{"type":"array","items":{"$ref":"#/$defs/condition"}}}},{"required":["any"],"properties":{"any":{"type":"array","items":{"$ref":"#/$defs/condition"}}}},{"required":["not"],"properties":{"not":{"$ref":"#/$defs/condition"}}}]}` |

## `$defs.pathEnv` {#fields-36}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `dirs` | `array` | oui | `{"minItems":1}` |
| `option` | `string` | non | `{"default":"add_to_path"}` |
| `when` | `#/$defs/condition` | non | — |

## `$defs.hook` {#fields-37}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `run` | `string` | oui | — |
| `args` | `array` | non | — |
| `timeout_s` | `integer` | non | `{"minimum":1,"default":60}` |
| `on_failure` | `any` | non | `{"enum":["rollback","warn","ignore","abort"],"default":"rollback"}` |
| `elevated` | `boolean` | non | `{"default":false}` |
| `hidden` | `boolean` | non | `{"default":true}` |

## `$defs.choice/oneOf/2` {#fields-38}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `value` | `string` | oui | — |
| `label` | `#/$defs/text` | non | — |

## `$defs.option` {#fields-39}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `id` | `string` | oui | `{"pattern":"^[a-z0-9_]{1,64}$"}` |
| `type` | `any` | oui | `{"enum":["bool","string","int","number","choice","multi_choice","path","text"]}` |
| `label` | `#/$defs/text` | non | — |
| `description` | `#/$defs/text` | non | — |
| `default` | `any` | oui | — |
| `page` | `string` | non | `{"default":"general"}` |
| `required` | `boolean` | non | `{"default":false}` |
| `modifiable` | `boolean` | non | `{"default":true}` |
| `when` | `#/$defs/condition` | non | — |
| `option` | `string` | non | — |
| `pattern` | `string` | non | — |
| `min_length` | `integer` | non | `{"minimum":0}` |
| `max_length` | `integer` | non | `{"minimum":0}` |
| `placeholder` | `string` | non | — |
| `min` | `number` | non | — |
| `max` | `number` | non | — |
| `step` | `number` | non | — |
| `choices` | `array` | non | `{"minItems":1}` |
| `display` | `any` | non | `{"enum":["radio","dropdown"]}` |
| `min_selected` | `integer` | non | `{"minimum":0}` |
| `max_selected` | `integer` | non | `{"minimum":0}` |
| `path_kind` | `any` | non | `{"enum":["directory","file"],"default":"directory"}` |
| `must_exist` | `boolean` | non | — |
| `create` | `boolean` | non | `{"default":false}` |
