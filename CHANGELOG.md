# Changelog

## [0.9.12](https://github.com/sokcuri/hdTrans/compare/v0.9.11...v0.9.12) (2027-01-02)


### Features

* **why:** show the text that the word search leaves unread ([#1033](https://github.com/sokcuri/hdTrans/issues/1033)) ([59802d3](https://github.com/sokcuri/hdTrans/commit/59802d37de4480758917245de61dd4da35fd8196))


### Bug Fixes

* **dicts:** read everyday kana and mixed spellings as whole words ([#1021](https://github.com/sokcuri/hdTrans/issues/1021)) ([82c46b3](https://github.com/sokcuri/hdTrans/commit/82c46b30e5cb967dc0112a15cd90a230ff95c903))
* **names:** read full names by the public reading of the bearer ([#1038](https://github.com/sokcuri/hdTrans/issues/1038)) ([83cbefd](https://github.com/sokcuri/hdTrans/commit/83cbefdfa720fc902701e22d98397aba2f051e62))
* **names:** read speaker tags inside a line and split words after a name ([#1024](https://github.com/sokcuri/hdTrans/issues/1024)) ([bcae412](https://github.com/sokcuri/hdTrans/commit/bcae41260397a411d80724574a5d36260feb7cdd))
* **names:** read surnames and given names by their usual reading ([#1029](https://github.com/sokcuri/hdTrans/issues/1029)) ([f96aa11](https://github.com/sokcuri/hdTrans/commit/f96aa1138d50ebe8634c0e9003c57ccae5e5d2f2))
* **names:** read the surname 玉川 as 타마가와 again ([#1027](https://github.com/sokcuri/hdTrans/issues/1027)) ([54cbcac](https://github.com/sokcuri/hdTrans/commit/54cbcacce7f10d3c88edc35d38d7e1d07473667f))
* **release:** contracted negatives and prohibitions, kana and katakana words read whole, public readings of names, less computation ([41f1e7e](https://github.com/sokcuri/hdTrans/commit/41f1e7e71c9204b62067212743321df2f300e31d))
* **rules:** read ぞ after a predicate of state as what is so, not as a will ([#1036](https://github.com/sokcuri/hdTrans/issues/1036)) ([2372b9c](https://github.com/sokcuri/hdTrans/commit/2372b9ca92a18437f28c5e7e0c3c3ab3b24e68ed))
* **rules:** read 厳しすぎるなと注意した as forbidden and 毎日 大儀である as a chore ([#1039](https://github.com/sokcuri/hdTrans/issues/1039)) ([d922a06](https://github.com/sokcuri/hdTrans/commit/d922a060d7a3abc876a69285f45fb913c2cbbb04))
* **segment:** keep everyday kana words whole after an ending ([#1018](https://github.com/sokcuri/hdTrans/issues/1018)) ([0fb3bb1](https://github.com/sokcuri/hdTrans/commit/0fb3bb1af155636c5752ea191994156c02ba68be))
* **userdict:** stop a crash after a user's verb and verbs without endings ([#1022](https://github.com/sokcuri/hdTrans/issues/1022)) ([03a4590](https://github.com/sokcuri/hdTrans/commit/03a459086e77affccb77120004524e4b9463ef32))
* **words:** read Japanese words written in katakana as the words ([#1028](https://github.com/sokcuri/hdTrans/issues/1028)) ([401cb90](https://github.com/sokcuri/hdTrans/commit/401cb90bd01aadc43e70fe2c91723ce0214f4b2e))
* **words:** read katakana verbs before んだ as verbs, not denials ([#1031](https://github.com/sokcuri/hdTrans/issues/1031)) ([56d0aea](https://github.com/sokcuri/hdTrans/commit/56d0aea9051d8d3165e20b0b85fb0ed0f3de0dcd))
* **words:** read words whose first kana went to the word before ([#1035](https://github.com/sokcuri/hdTrans/issues/1035)) ([694ce14](https://github.com/sokcuri/hdTrans/commit/694ce14b2be230e35412ad1f8185a37cd2fe9ed2))
* **words:** read 一緒くた, ずるする, 思い切っている and 大儀であった by their sense ([#1037](https://github.com/sokcuri/hdTrans/issues/1037)) ([341ad0b](https://github.com/sokcuri/hdTrans/commit/341ad0b7b7e435fa6b3f645f7bc0ce8ca2823a83))


### Performance Improvements

* **core:** keep the cost of a line in step with its length ([#1020](https://github.com/sokcuri/hdTrans/issues/1020)) ([65ab98f](https://github.com/sokcuri/hdTrans/commit/65ab98f194f990d0989d8db609e6eda4451d13ae))
* **dict:** search builtin tables in place and keep one atom of each kind ([#1019](https://github.com/sokcuri/hdTrans/issues/1019)) ([0582702](https://github.com/sokcuri/hdTrans/commit/0582702bf3fef44cf316f0ba66ddff78d083e4c6))
* **rules:** test only the constraint rules and classes a word can meet ([#1016](https://github.com/sokcuri/hdTrans/issues/1016)) ([7b66234](https://github.com/sokcuri/hdTrans/commit/7b6623419b1f46961c72706a7b45278678453c6c))
* **sound:** look up the name and the sound of a lisped spelling within the longest key ([#1030](https://github.com/sokcuri/hdTrans/issues/1030)) ([dce30f7](https://github.com/sokcuri/hdTrans/commit/dce30f7ce175fca3be513bf047ec73e301a3d58d))

## [0.9.11](https://github.com/sokcuri/hdTrans/compare/v0.9.10...v0.9.11) (2026-12-31)


### Bug Fixes

* **dict:** give common words the sense their line shows ([#1001](https://github.com/sokcuri/hdTrans/issues/1001)) ([5d35c5a](https://github.com/sokcuri/hdTrans/commit/5d35c5a69159d2ad087e544315bf03c53352add5))
* **dict:** read missing kana verbs whole and leave auxiliaries their first kana ([#990](https://github.com/sokcuri/hdTrans/issues/990)) ([3a4ec2e](https://github.com/sokcuri/hdTrans/commit/3a4ec2e951e5ba9bd1104958efb63b6ae39d3560))
* **dicts:** read compounds, がん and 明け after a noun as whole words ([#1007](https://github.com/sokcuri/hdTrans/issues/1007)) ([15907a2](https://github.com/sokcuri/hdTrans/commit/15907a2dfbc7672f3454504f8cd384df3e1506fd))
* **kana:** read everyday nouns spelled in kana in lines written in kana ([#992](https://github.com/sokcuri/hdTrans/issues/992)) ([2b26dd0](https://github.com/sokcuri/hdTrans/commit/2b26dd0aed19fd85118d81169e7fcbe2b0889eb9))
* **names:** read name parts and ruby readings where the text shows a person ([#994](https://github.com/sokcuri/hdTrans/issues/994)) ([eaa2eba](https://github.com/sokcuri/hdTrans/commit/eaa2eba82ca6b310619105510ef58c275f755bd7))
* **normalize:** read Kansai forms as their standard equivalents ([#989](https://github.com/sokcuri/hdTrans/issues/989)) ([81cb0a2](https://github.com/sokcuri/hdTrans/commit/81cb0a20e29cbd2f18f062fd3f3c09517306a650))
* **register:** roll back the comma, copula and event-verb level rules ([#1000](https://github.com/sokcuri/hdTrans/issues/1000)) ([a5178fc](https://github.com/sokcuri/hdTrans/commit/a5178fc816abfbddc4369000678c6344ed287350))
* **release:** fewer lost and reversed meanings, common word senses, ruby readings and joined caption lines ([aca5e0a](https://github.com/sokcuri/hdTrans/commit/aca5e0a6e2f9db54457ef6fc7df0c48edef3df8b))
* **ruby:** choose verbs and adjectives by the ruby over their stem ([#996](https://github.com/sokcuri/hdTrans/issues/996)) ([b112355](https://github.com/sokcuri/hdTrans/commit/b1123555c13468c6f5cfb9346d9da247baaaaa63))
* **ruby:** read a base by the ruby over it ([#993](https://github.com/sokcuri/hdTrans/issues/993)) ([57acb23](https://github.com/sokcuri/hdTrans/commit/57acb2341571152911c2e195bd5e7a08287462b2))
* **ruby:** take a ruby for a name only where a person is called ([#1012](https://github.com/sokcuri/hdTrans/issues/1012)) ([dbff06c](https://github.com/sokcuri/hdTrans/commit/dbff06c457f78578b3d21e62b5d4f3a906a559e6))
* **rules:** keep quoted prohibitions and kana nouns before んなら ([#1006](https://github.com/sokcuri/hdTrans/issues/1006)) ([26b172f](https://github.com/sokcuri/hdTrans/commit/26b172f3dd61c5824406248a4720dbf450994686))
* **rules:** keep the progressive of giving verbs in contracted ている endings ([#1002](https://github.com/sokcuri/hdTrans/issues/1002)) ([0498445](https://github.com/sokcuri/hdTrans/commit/04984456aa5e9f58d0f42122c7877d6dce90e782))
* **rules:** keep what 0.9.10 read right in よ, から, とかない and line breaks ([#1011](https://github.com/sokcuri/hdTrans/issues/1011)) ([fda2049](https://github.com/sokcuri/hdTrans/commit/fda20498185b01c0e6752b9af5c1c881a8e4da48))
* **rules:** keep words that a favour, a negative or a contraction lost ([#1004](https://github.com/sokcuri/hdTrans/issues/1004)) ([ff5fe18](https://github.com/sokcuri/hdTrans/commit/ff5fe18ae2a54d418be8cf0e2f6a12b9810a53e5))
* **rules:** keep いる after すぎる, states in てんだ and ある at a line start ([#1009](https://github.com/sokcuri/hdTrans/issues/1009)) ([c53ca7c](https://github.com/sokcuri/hdTrans/commit/c53ca7c3bdb2c95cfb14493ee1ea6e651880fece))
* **rules:** narrow favour, clock time and interjection readings to their own lines ([#997](https://github.com/sokcuri/hdTrans/issues/997)) ([6cb0565](https://github.com/sokcuri/hdTrans/commit/6cb0565427d5bfc2097a8fd0b59c58a3267036fe))
* **rules:** quote and ask before a space as the full sentence does ([#1008](https://github.com/sokcuri/hdTrans/issues/1008)) ([e7116a9](https://github.com/sokcuri/hdTrans/commit/e7116a92a5f0f8c702de3a4755a3d43feb13e76f))
* **rules:** read a noun before とかな, とかないと and ときたら as a noun ([#1013](https://github.com/sokcuri/hdTrans/issues/1013)) ([9a57cc4](https://github.com/sokcuri/hdTrans/commit/9a57cc4df5360fcc8879b3aff7288002d1c6d545))
* **rules:** read a raised よ as a statement and an offered act as a promise ([#998](https://github.com/sokcuri/hdTrans/issues/998)) ([79ff77d](https://github.com/sokcuri/hdTrans/commit/79ff77d00edb35797b6391563ed63c97d599c9fd))
* **rules:** read clock times, degrees and small openings by their own line ([#1010](https://github.com/sokcuri/hdTrans/issues/1010)) ([efde882](https://github.com/sokcuri/hdTrans/commit/efde8826991929269c9bbba90aad37a0e2684b6a))
* **rules:** read common sentence frames by the words around them ([#988](https://github.com/sokcuri/hdTrans/issues/988)) ([5ed6bc9](https://github.com/sokcuri/hdTrans/commit/5ed6bc9fc0244f2b1a67b1a58abe70c3685e262f))
* **rules:** read contractions, quoting って and denied ways as their full forms ([#999](https://github.com/sokcuri/hdTrans/issues/999)) ([1acfa25](https://github.com/sokcuri/hdTrans/commit/1acfa25c0c682082612bb226dc377a039adb8136))
* **rules:** read endings and connectives by the words around them ([#991](https://github.com/sokcuri/hdTrans/issues/991)) ([43d07c7](https://github.com/sokcuri/hdTrans/commit/43d07c7dbd256cb213b4d57cec735c9bacb004fb))
* **wrapped:** join a word across a line break only where both lines carry it ([#1005](https://github.com/sokcuri/hdTrans/issues/1005)) ([eb52a03](https://github.com/sokcuri/hdTrans/commit/eb52a030dc8518060b2f6a468e912a8c50a02ed3))
* **wrapped:** keep words whole across caption line breaks ([#995](https://github.com/sokcuri/hdTrans/issues/995)) ([c3815d7](https://github.com/sokcuri/hdTrans/commit/c3815d72d6e033dbb94cb6fb2a2b47c58e4af74b))

## [0.9.10](https://github.com/sokcuri/hdTrans/compare/v0.9.9...v0.9.10) (2026-12-25)


### Bug Fixes

* **names:** keep a two-kanji surname whole before the word after it ([#983](https://github.com/sokcuri/hdTrans/issues/983)) ([a1b5f8a](https://github.com/sokcuri/hdTrans/commit/a1b5f8aeb66581c2ccadfae83f612a11aff6e757))
* **names:** read caption speaker labels as names and start the speech after them ([#979](https://github.com/sokcuri/hdTrans/issues/979)) ([47169b1](https://github.com/sokcuri/hdTrans/commit/47169b1691b46a86c3d6c6d111a6bc6ff34926ac))
* **names:** read nicknames and titles in the name layer by what the key says ([#977](https://github.com/sokcuri/hdTrans/issues/977)) ([f77f5fd](https://github.com/sokcuri/hdTrans/commit/f77f5fdce499773f25c122f6c78f3ad2bbc77188))
* **pipeline:** keep long runs of rare kana from taking minutes ([#981](https://github.com/sokcuri/hdTrans/issues/981)) ([5476b16](https://github.com/sokcuri/hdTrans/commit/5476b16e75b0f4df2140a6e273de4ab54d383f37))
* **register:** keep one polite level through a quoted sentence ([#984](https://github.com/sokcuri/hdTrans/issues/984)) ([3e19117](https://github.com/sokcuri/hdTrans/commit/3e19117b91349940ffafdba30b23484abc6e0c21))
* **release:** faster translation, reported word fixes, stretched words and steadier speech level ([5f6a886](https://github.com/sokcuri/hdTrans/commit/5f6a8860efd315879f0af7dece4aa0b03859b6c8))
* **rules:** write the Korean of a verb only on a word that conjugates ([#980](https://github.com/sokcuri/hdTrans/issues/980)) ([8accee1](https://github.com/sokcuri/hdTrans/commit/8accee1e3ea220c18b379e7ee258a0bafd3a82ff))
* **sound:** read stretched, clipped and paused kana words as the word ([#985](https://github.com/sokcuri/hdTrans/issues/985)) ([f3b14ea](https://github.com/sokcuri/hdTrans/commit/f3b14ea787c459326acc291fba3aa9d4530e6ddd))
* **words:** read ten words by the sense their context gives ([#982](https://github.com/sokcuri/hdTrans/issues/982)) ([fcc735b](https://github.com/sokcuri/hdTrans/commit/fcc735bb69063d2aad77ad6fe4d9596900cc84ec))


### Performance Improvements

* **core:** cut the cost of translating a line by about 30% ([#978](https://github.com/sokcuri/hdTrans/issues/978)) ([ffc9017](https://github.com/sokcuri/hdTrans/commit/ffc9017541c3f5a28aff87f6bc180aa6433ade10))

## [0.9.9](https://github.com/sokcuri/hdTrans/compare/v0.9.8...v0.9.9) (2026-11-26)


### Features

* **cli:** register hdTrans as the ezTrans XP folder that host tools read ([#956](https://github.com/sokcuri/hdTrans/issues/956)) ([d6943bb](https://github.com/sokcuri/hdTrans/commit/d6943bba12f7c71abfa4a516335398a0e41b1fbb))


### Bug Fixes

* **names:** keep proper rows of the base and name layers from reading common words as names ([#969](https://github.com/sokcuri/hdTrans/issues/969)) ([29e99fa](https://github.com/sokcuri/hdTrans/commit/29e99fa9b4090e4bbb776d508233a2b85245ddd0))
* **names:** read document names by their person rows and propose the persons a document confirms ([#960](https://github.com/sokcuri/hdTrans/issues/960)) ([08bc106](https://github.com/sokcuri/hdTrans/commit/08bc1065210bd3ea1211abe647ee4c7f2fdedea5))
* **release:** cut name, sense and ending mistranslations in game dialogue and captions ([0577c9c](https://github.com/sokcuri/hdTrans/commit/0577c9c5798d9efaa31e121159f4119b76439455))
* **rewrites:** read じゃない after a predicate as the tag 잖아 and てもらえる as the giver's 주다 ([#964](https://github.com/sokcuri/hdTrans/issues/964)) ([3e9c3e1](https://github.com/sokcuri/hdTrans/commit/3e9c3e12886a05d4deb3582aa64b5d5b55e5ebb4))
* **rules:** read lone いる, potential negation, rough ねえ and the ず form of す verbs ([#961](https://github.com/sokcuri/hdTrans/issues/961)) ([811915c](https://github.com/sokcuri/hdTrans/commit/811915c4d10519d29d0cce24f88b6720bc7ac604))
* **rules:** read Vたところで, でもなんでもない, stem + 始めて, なんてない and set phrases by their pattern ([#966](https://github.com/sokcuri/hdTrans/issues/966)) ([974c056](https://github.com/sokcuri/hdTrans/commit/974c0560461c47f89d4b2191a835e575c12fc3e2))
* **sound:** read utterance-opening interjections, drawn words and どうも by their sound ([#963](https://github.com/sokcuri/hdTrans/issues/963)) ([9199260](https://github.com/sokcuri/hdTrans/commit/91992606669b66e6582353df628e6213d46e0294))
* **words:** default あれ, あんな, 奴, もう, いい, ちょっと and あの to their ordinary readings ([#967](https://github.com/sokcuri/hdTrans/issues/967)) ([e97fefb](https://github.com/sokcuri/hdTrans/commit/e97fefbddf88775d4484dbb187f9f6ac0c8ae68f))
* **words:** read verb stems by their dictionary form and keep longer keys from cutting words ([#968](https://github.com/sokcuri/hdTrans/issues/968)) ([a96a9f7](https://github.com/sokcuri/hdTrans/commit/a96a9f788d19249c36c2debe481f2f8cae43a142))
* **words:** read なにも, かわす, くるむ, 向こう, 組, N年, 大切, 味方, 引く and katakana native words by their sense ([#962](https://github.com/sokcuri/hdTrans/issues/962)) ([069f5b7](https://github.com/sokcuri/hdTrans/commit/069f5b785b74f2d1c7cd37ae7c05ac7d825d95eb))
* **words:** read の中, 出そう, なめる, 襲われる and words of the body by the words around them ([#965](https://github.com/sokcuri/hdTrans/issues/965)) ([3cae644](https://github.com/sokcuri/hdTrans/commit/3cae644d7f05ff8e58ab387dbaf514db52393abf))
* **words:** read 孕む as pregnancy and the interjection はっ by its sound ([#957](https://github.com/sokcuri/hdTrans/issues/957)) ([4f4b2e0](https://github.com/sokcuri/hdTrans/commit/4f4b2e07e53ddf7533d455bcdc29810404bf2c1d))
* **wrapped:** join caption lines cut inside a word, an ending or before a case particle ([#970](https://github.com/sokcuri/hdTrans/issues/970)) ([ae73d47](https://github.com/sokcuri/hdTrans/commit/ae73d47a616153c33da39635d32793a8c801622f))


### Performance Improvements

* **core:** cut the first-line delay and the memory of long kana lines ([#958](https://github.com/sokcuri/hdTrans/issues/958)) ([892f7a5](https://github.com/sokcuri/hdTrans/commit/892f7a58f95573f59e9493876d8d7de36ec880ed))

## [0.9.8](https://github.com/sokcuri/hdTrans/compare/v0.9.7...v0.9.8) (2026-11-21)


### Features

* **word:** let the split lattice keep a kana noun whole where the search would cut it before a particle ([#929](https://github.com/sokcuri/hdTrans/issues/929)) ([60b236f](https://github.com/sokcuri/hdTrans/commit/60b236f51256cc054c1a2e0ead14a51bfc1224cd))


### Bug Fixes

* **colloquial:** read small vowels inside a word as the long vowel of a dictionary word ([#914](https://github.com/sokcuri/hdTrans/issues/914)) ([6c8c360](https://github.com/sokcuri/hdTrans/commit/6c8c3600ecf73ce091516567e9b983957be49514))
* **dict:** add missing words, read 着 after a place as 도착 and drop junk katakana rows ([#936](https://github.com/sokcuri/hdTrans/issues/936)) ([43c1ee8](https://github.com/sokcuri/hdTrans/commit/43c1ee89a8fdee73c02db71f4afe445a7edaa7e8))
* **dict:** read 売り as 매도 only on finance cues and add missing idioms and cue senses ([#940](https://github.com/sokcuri/hdTrans/issues/940)) ([0ad7214](https://github.com/sokcuri/hdTrans/commit/0ad72148531a613a02fe105494fc3c294f30bffe))
* **dict:** read 外れ as 변두리 after a place and 꽝 otherwise ([#946](https://github.com/sokcuri/hdTrans/issues/946)) ([85e4c07](https://github.com/sokcuri/hdTrans/commit/85e4c0764bc3f69ee013d19ed68d6f2037c9f53f))
* **endings:** read desiderative たそう, past hearsay, なんなのだ, 何でもございません and しかねん by construction ([#918](https://github.com/sokcuri/hdTrans/issues/918)) ([4356870](https://github.com/sokcuri/hdTrans/commit/4356870d2a5e14221b1a336543cce8d7e28bfc39))
* **endings:** read drawn orders, prohibitions, quoted negative requests and conditions by construction ([#941](https://github.com/sokcuri/hdTrans/issues/941)) ([545b406](https://github.com/sokcuri/hdTrans/commit/545b406c5c5bbf6f7f0536b572a3d21efaf3c31a))
* **endings:** read sentence-final すね, ですね and やすね as the ending, not the noun すね ([#943](https://github.com/sokcuri/hdTrans/issues/943)) ([cb57114](https://github.com/sokcuri/hdTrans/commit/cb5711403718b2223949537da4528d4a2ae63bfd))
* **idiom:** add missing idioms and read kana verb senses only with a source cue ([#926](https://github.com/sokcuri/hdTrans/issues/926)) ([36aaef6](https://github.com/sokcuri/hdTrans/commit/36aaef62b2f6e044b7c7785436aaf4d4a7ce138f))
* **katakana:** do not read a katakana word after a kanji word as the okurigana of its last kanji ([#945](https://github.com/sokcuri/hdTrans/issues/945)) ([0cc573f](https://github.com/sokcuri/hdTrans/commit/0cc573fee66076f1fcca89cf92c1a189c7b5d4cb))
* **katakana:** read Japanese written in katakana through its hiragana form ([#924](https://github.com/sokcuri/hdTrans/issues/924)) ([5c80754](https://github.com/sokcuri/hdTrans/commit/5c8075481de601259c148e5492a24fda41a1a888))
* **katakana:** read katakana-written native nouns and okurigana through their hiragana form ([#937](https://github.com/sokcuri/hdTrans/issues/937)) ([23bf966](https://github.com/sokcuri/hdTrans/commit/23bf96635a9167f926c8dfc199c6e5508f316575))
* **names:** read layer kana names with no word row as names where a bare name stands ([#928](https://github.com/sokcuri/hdTrans/issues/928)) ([58be767](https://github.com/sokcuri/hdTrans/commit/58be767ab9a786c8aa68e00e9723cb5483fd3057))
* **names:** read the と after a closing quote bracket as the quote, not a layer name ([#934](https://github.com/sokcuri/hdTrans/issues/934)) ([c62b453](https://github.com/sokcuri/hdTrans/commit/c62b4531f9de01107006ed7f6a9a5375f4698818))
* **normalize:** ask the dictionary and names before rewriting, and read more dialect and colloquial forms ([#923](https://github.com/sokcuri/hdTrans/issues/923)) ([f445944](https://github.com/sokcuri/hdTrans/commit/f4459441814ec3bbfeae42429516e0bdc99b0583))
* **normalize:** read regional and spoken forms as standard ones ([#942](https://github.com/sokcuri/hdTrans/issues/942)) ([657c066](https://github.com/sokcuri/hdTrans/commit/657c066f148fa72b2257a031dff2410bb95d4c85))
* **release:** cut critical mistranslations by cause and win back speed and memory ([fdd1953](https://github.com/sokcuri/hdTrans/commit/fdd19532b1a78e83b1344ecb3069a963625d450d))
* **speech:** ask ますよ？ with -요?, keep humble お/ご〜する, lower 인 겁니다 and ♪ lines ([#927](https://github.com/sokcuri/hdTrans/issues/927)) ([5ce15d5](https://github.com/sokcuri/hdTrans/commit/5ce15d53a0cbd811e66cf29c1c8e0b31c38a8139))
* **speech:** lower polite ends written in one word with an auxiliary or a noun ([#919](https://github.com/sokcuri/hdTrans/issues/919)) ([bedd048](https://github.com/sokcuri/hdTrans/commit/bedd0488819e7aa9b459dae3bb28fbef75cc5efe))
* **word:** keep forced user entries before the verb-over-noun reorder and bound the quoted-order walk ([#944](https://github.com/sokcuri/hdTrans/issues/944)) ([7042a95](https://github.com/sokcuri/hdTrans/commit/7042a9518817b2d47a86217f6dbd6491fb44ddba))
* **word:** read a verb stem before a particle as its noun and yield noun rows to the verb before て ([#939](https://github.com/sokcuri/hdTrans/issues/939)) ([de1ea5d](https://github.com/sokcuri/hdTrans/commit/de1ea5d29306185d50a3ca59cd21ee9773e84a44))
* **words:** read taru stems as adverbs before verbs, のまま, kana compounds and kana noun senses ([#913](https://github.com/sokcuri/hdTrans/issues/913)) ([9ae9b3c](https://github.com/sokcuri/hdTrans/commit/9ae9b3c1f8783b5a2a8d94a21b0859e3c5dfbdab))


### Performance Improvements

* **constructions:** keep a scan's memo across the rows that fire outside its reach ([#917](https://github.com/sokcuri/hdTrans/issues/917)) ([5945ecc](https://github.com/sokcuri/hdTrans/commit/5945ecc09100e05c100617a2125cb8ee0d56639d))
* **constructions:** read the quote state of a word from the marks found once for the line ([#915](https://github.com/sokcuri/hdTrans/issues/915)) ([db18d45](https://github.com/sokcuri/hdTrans/commit/db18d45b7cf6898aaaf2ab081ed80b98120d6fba))
* **constructions:** remember unbounded scans while no row fires ([#911](https://github.com/sokcuri/hdTrans/issues/911)) ([1a8919c](https://github.com/sokcuri/hdTrans/commit/1a8919cff4cf127d79611fd4eb241fce1b454eb8))
* **dialect:** remember the sentence and question word QuestionBefore found for the place asked last ([#920](https://github.com/sokcuri/hdTrans/issues/920)) ([d68cc79](https://github.com/sokcuri/hdTrans/commit/d68cc79d913385ddf601e17a45740737855c6458))
* **dict:** give the row arrays of the dictionary load back to the system when it ends ([#952](https://github.com/sokcuri/hdTrans/issues/952)) ([b89ea3d](https://github.com/sokcuri/hdTrans/commit/b89ea3d1407d15d761794758cd7f913732e52445))
* **dict:** shadow the rows of earlier files once after all files are read ([#947](https://github.com/sokcuri/hdTrans/issues/947)) ([c573249](https://github.com/sokcuri/hdTrans/commit/c5732494f96506b1d0f8161cfeda15929dd33618))
* **names:** read a kana run's start and words once for all its honorifics ([#930](https://github.com/sokcuri/hdTrans/issues/930)) ([fbe7518](https://github.com/sokcuri/hdTrans/commit/fbe75181f9d98986c1db11957390bf35c91c7b5b))
* **names:** read the cues of a long line without scanning to its end ([#907](https://github.com/sokcuri/hdTrans/issues/907)) ([2bd7f69](https://github.com/sokcuri/hdTrans/commit/2bd7f6933d9342eaf07b35f7bbe30bab8aee7e81))
* **names:** stop counting the morae before an honorific at five ([#925](https://github.com/sokcuri/hdTrans/issues/925)) ([49d2537](https://github.com/sokcuri/hdTrans/commit/49d25377c2b8f34b603face26d72af6cf6f10921))
* **normalize:** keep one scan across the matches of a replace ([#912](https://github.com/sokcuri/hdTrans/issues/912)) ([ee12863](https://github.com/sokcuri/hdTrans/commit/ee128632405ac33108f93b3772fc3da1a1132e4f))
* **normalize:** walk the run before a place once per pattern scan ([#908](https://github.com/sokcuri/hdTrans/issues/908)) ([dfd2c48](https://github.com/sokcuri/hdTrans/commit/dfd2c48d4fecf8d7248851c916b791011cfd6d97))
* **pipeline:** ask the dictionary once per scan for kana stems before と and sound keys, and only where a dialect pronoun starts ([#948](https://github.com/sokcuri/hdTrans/issues/948)) ([5d42bcf](https://github.com/sokcuri/hdTrans/commit/5d42bcfc97a62a17787aabc398108d10786b77ad))
* **seg:** give back the kana lattice's probe allocations and skip lookups it cannot use ([#951](https://github.com/sokcuri/hdTrans/issues/951)) ([f4e5c1f](https://github.com/sokcuri/hdTrans/commit/f4e5c1f598d3810b247f6cc1ba3848a1089116f2))
* **seg:** reuse the search's lookup in the kana lattice's row check ([#931](https://github.com/sokcuri/hdTrans/issues/931)) ([1ce933a](https://github.com/sokcuri/hdTrans/commit/1ce933a557bb0b1c4640e579f8d9f0113c563450))
* **sound:** drop a chain after a word once its second sound is found ([#922](https://github.com/sokcuri/hdTrans/issues/922)) ([ad939f1](https://github.com/sokcuri/hdTrans/commit/ad939f1b89eabf53e163f6faa0bd9ccc7b69d552))
* **text:** find Japanese substrings by their last byte in the line scans ([#949](https://github.com/sokcuri/hdTrans/issues/949)) ([535645a](https://github.com/sokcuri/hdTrans/commit/535645ad50227b7a8abb5fbe75405fbed9ae525c))
* **word:** give the ending table again without making its records when its candidates repeat ([#950](https://github.com/sokcuri/hdTrans/issues/950)) ([6eaae35](https://github.com/sokcuri/hdTrans/commit/6eaae353b2f1c42b3b95e90b9fa8d5bb5e2315fb))
* **word:** give the ending table records again when a verb looks them up again ([#916](https://github.com/sokcuri/hdTrans/issues/916)) ([976a6f7](https://github.com/sokcuri/hdTrans/commit/976a6f76fdf97d4e6efe5cad88b626a28039f2ca))
* **word:** keep a copy chain for each start inside a repeated unit ([#910](https://github.com/sokcuri/hdTrans/issues/910)) ([7501519](https://github.com/sokcuri/hdTrans/commit/7501519fb145e237f2a238d261c4abc8cb36c1b5))
* **word:** remember the nearest words of a chain in the misread features ([#909](https://github.com/sokcuri/hdTrans/issues/909)) ([6846c64](https://github.com/sokcuri/hdTrans/commit/6846c6457df1a1bc0b8d4d3c5c87f7077b56719d))
* **word:** stop comparing and copying the whole token around each lookup ([#921](https://github.com/sokcuri/hdTrans/issues/921)) ([fb3614c](https://github.com/sokcuri/hdTrans/commit/fb3614cd8e6871c69b23c3cb1b7a0d903e516c59))

## [0.9.7](https://github.com/sokcuri/hdTrans/compare/v0.9.6...v0.9.7) (2026-11-20)


### Features

* **word:** add a split cost table and show split provenance in --why ([#887](https://github.com/sokcuri/hdTrans/issues/887)) ([6b1cfbb](https://github.com/sokcuri/hdTrans/commit/6b1cfbb60c24aaf6f21e8b146fa172fb5e94b42f))
* **word:** let the split lattice decide a kanji run that longest match would leave one kanji over ([#899](https://github.com/sokcuri/hdTrans/issues/899)) ([073afc5](https://github.com/sokcuri/hdTrans/commit/073afc52190e0a4a0b18615e17890a3f229b2eb3))
* **word:** let the split lattice read a katakana run by sound where every word reading leaves a stray piece ([#894](https://github.com/sokcuri/hdTrans/issues/894)) ([c43d483](https://github.com/sokcuri/hdTrans/commit/c43d4836266b72c77f0984bec4bcef2e3e1b2119))


### Bug Fixes

* **constructions:** read について before speaking as 에 대해, headline 巡り as 둘러싸고, past+そう as hearsay ([#863](https://github.com/sokcuri/hdTrans/issues/863)) ([a5106f5](https://github.com/sokcuri/hdTrans/commit/a5106f5b0ecea53d87e1ee35c73a422db1c4f10b))
* **dialect:** read Kansai ちゃう, たれ, でけん, Kyushu よか, なか, おらす and spoken くね？, じゃあない as standard forms ([#859](https://github.com/sokcuri/hdTrans/issues/859)) ([861f0b4](https://github.com/sokcuri/hdTrans/commit/861f0b4cc645dce587cd30057cdf9d92735550b0))
* **dict:** read common hiragana words as their kanji words, and くま dark circles as 다크서클 ([#901](https://github.com/sokcuri/hdTrans/issues/901)) ([ca7e21c](https://github.com/sokcuri/hdTrans/commit/ca7e21c1f87e7e5d89919ea86e799b981d91d18b))
* **dict:** read common kana-only words, kana ひく by its argument and うちに来る as 집에 오다 ([#855](https://github.com/sokcuri/hdTrans/issues/855)) ([ecf21fa](https://github.com/sokcuri/hdTrans/commit/ecf21fa417b26633a7617c17490482083b311bdf))
* **dict:** read frequent words by their common meaning ([#883](https://github.com/sokcuri/hdTrans/issues/883)) ([b783685](https://github.com/sokcuri/hdTrans/commit/b783685a71edab486e2bc45ad443329bf573a9d7))
* **dict:** read missing and misread kanji words by their meaning ([#860](https://github.com/sokcuri/hdTrans/issues/860)) ([a416218](https://github.com/sokcuri/hdTrans/commit/a4162187be5ec02fba9e69a1e8efbb47336f2580))
* **dict:** read missing compounds, verbs and spellings by meaning ([#879](https://github.com/sokcuri/hdTrans/issues/879)) ([158d776](https://github.com/sokcuri/hdTrans/commit/158d776708b1157b785d11d038fd3a2759385160))
* **dict:** read rarer words by their meaning, いくら roe, 折り返し, sumo verbs, thing-subject なくなる and のうちに ([#891](https://github.com/sokcuri/hdTrans/issues/891)) ([94e8f0e](https://github.com/sokcuri/hdTrans/commit/94e8f0e7a081d588ae44cf4f5b4cd1335800fa65))
* **dict:** read 無駄, 地元, 調子, 伸びる, 溢れる and other frequent words by meaning ([#885](https://github.com/sokcuri/hdTrans/issues/885)) ([4877c7d](https://github.com/sokcuri/hdTrans/commit/4877c7d9d4328298f798b6dce238d25176f21952))
* **dict:** read 甘い of a person, 着いて来る, 試合, 同社 and frequent words by meaning ([#880](https://github.com/sokcuri/hdTrans/issues/880)) ([343b848](https://github.com/sokcuri/hdTrans/commit/343b8483d0708779c1f5acbc6f5742b5e0ddaebc))
* **endings:** read a final な by its verb and the mark after it, not as 는데 ([#886](https://github.com/sokcuri/hdTrans/issues/886)) ([c128dd2](https://github.com/sokcuri/hdTrans/commit/c128dd2da941297a5662bbde44504688ff605dd8))
* **endings:** read ずして, なんだい, なんじゃ, ましたな, てましたか and かねない by their construction ([#896](https://github.com/sokcuri/hdTrans/issues/896)) ([3cc848f](https://github.com/sokcuri/hdTrans/commit/3cc848f467234843245f10d04a6e3f334a0b3831))
* **grammar:** keep the negation of しか, ませんように, ないであげる and てたまるものか; read なんか after a noun as the particle and quote-final だって ([#881](https://github.com/sokcuri/hdTrans/issues/881)) ([4227220](https://github.com/sokcuri/hdTrans/commit/4227220e4815fdfdbc2b5e5d14a36a25ca4ab88c))
* **grammar:** read a kana second verb after a continuative as one chain, keep the copula after noun continuatives ([#890](https://github.com/sokcuri/hdTrans/issues/890)) ([59c51dd](https://github.com/sokcuri/hdTrans/commit/59c51dd8615af5bd0a3fe026c6434d8bfd40419b))
* **grammar:** read a kana verb stem before を, が or の as its noun ([#895](https://github.com/sokcuri/hdTrans/issues/895)) ([6217a69](https://github.com/sokcuri/hdTrans/commit/6217a6913d3e19810c7f3db8d313573f9c365bd0))
* **grammar:** read a noun with にしたって as (이)라고 해도 and それにしたって as 그렇다 해도 ([#856](https://github.com/sokcuri/hdTrans/issues/856)) ([ad687d5](https://github.com/sokcuri/hdTrans/commit/ad687d5e6f3441c9a7824b684f8163a5eb71ed98))
* **grammar:** read a verb continuative before a second verb as one chain ([#875](https://github.com/sokcuri/hdTrans/issues/875)) ([8e735bb](https://github.com/sokcuri/hdTrans/commit/8e735bb708719249f27fac15048744d2d3fd01e6))
* **grammar:** read 来たそうだ and 来たし as 来る, verbs before たい/そう, 詰まり, 延べ and めぐり ([#897](https://github.com/sokcuri/hdTrans/issues/897)) ([5ba59da](https://github.com/sokcuri/hdTrans/commit/5ba59daa3daa0058c3a262c54085ef4876a357fe))
* **idiom:** read idioms literally where the words can be literal, and the の form of idiom rows ([#888](https://github.com/sokcuri/hdTrans/issues/888)) ([af0ed7e](https://github.com/sokcuri/hdTrans/commit/af0ed7e0a255406967183cfde16afe02d629721c))
* **kana:** read kana words after a particle that ends a word, before two-kana particles, after a te form and after the first kana of には/にも ([#884](https://github.com/sokcuri/hdTrans/issues/884)) ([91f7cd5](https://github.com/sokcuri/hdTrans/commit/91f7cd57af0fcbe97cd7c37275aa035000fe1de2))
* **kana:** read kana words after two-kana particles and kanji nouns, kana nouns over one-kana stems, and lone kana runs by sound ([#882](https://github.com/sokcuri/hdTrans/issues/882)) ([03b9809](https://github.com/sokcuri/hdTrans/commit/03b9809366d24eb133710dd40d84c6a94ea82560))
* **names:** read a surname with a kana given name before a title, and a name before a kanji title, as one person ([#878](https://github.com/sokcuri/hdTrans/issues/878)) ([426f58c](https://github.com/sokcuri/hdTrans/commit/426f58cbaa91395e746c03efa58a384c29a210f5))
* **names:** read kana names learned before an honorific as names bare too, and called words and verb forms as names ([#864](https://github.com/sokcuri/hdTrans/issues/864)) ([52d94a4](https://github.com/sokcuri/hdTrans/commit/52d94a43355bb6de02aea1727204254ef194b89d))
* **names:** read kana names proven by さん bare, and end a sentence as a question only for real question words ([#892](https://github.com/sokcuri/hdTrans/issues/892)) ([3ac97ac](https://github.com/sokcuri/hdTrans/commit/3ac97ac84d0f1b7ba8fad4ecc8323e3916fa6573))
* **normalize:** read colloquial とく, ちゃいまして, ますのです, lisped でつ and the Kansai negative ん ([#889](https://github.com/sokcuri/hdTrans/issues/889)) ([2a9bb3f](https://github.com/sokcuri/hdTrans/commit/2a9bb3f24eabcd75372488766b47f7995b39aeab))
* **normalize:** read small-vowel stretches, spaced stammers, Kansai や after na-adjectives, rough ごらぁ and ちゃってん ([#898](https://github.com/sokcuri/hdTrans/issues/898)) ([3e3beff](https://github.com/sokcuri/hdTrans/commit/3e3beff6e5d11acd6c6e2646076a382282e98d0e))
* **normalize:** read ちゃうんだ, rough やした, western よった and the negative ん as standard forms ([#877](https://github.com/sokcuri/hdTrans/issues/877)) ([b8cc351](https://github.com/sokcuri/hdTrans/commit/b8cc35199f4dcebcea61810fc2e3109ab7ec3dc4))
* **release:** cut critical mistranslations and split katakana and kanji runs by cost ([1d74a95](https://github.com/sokcuri/hdTrans/commit/1d74a95ec1e74ff6a82dbac8fa2f8af529155db3))
* **segment:** read 同志国連携 as 동지국 연계, 同意見だ as 동의견이다 and lone rare kanji as kun nouns ([#874](https://github.com/sokcuri/hdTrans/issues/874)) ([b8708a0](https://github.com/sokcuri/hdTrans/commit/b8708a095125b58ecf7db29050982dbb5da6c1de))
* **segment:** split kanji-run ties where no kanji stays loose and let particle-initial kana verbs yield ([#868](https://github.com/sokcuri/hdTrans/issues/868)) ([b5ad4b9](https://github.com/sokcuri/hdTrans/commit/b5ad4b94540710e746e51a1e04f5fb004d563658))
* **sound:** read う～そ as 거짓말, うお、 as 우와, グーグル as 구글 and 数桁 as 몇 자리 ([#857](https://github.com/sokcuri/hdTrans/issues/857)) ([e5167a8](https://github.com/sokcuri/hdTrans/commit/e5167a8209ccb1633d19aa6a7c91273857b27b18))
* **voice:** read (ら)れ of an honoured subject's own act as respectful, and no potential without a cue ([#858](https://github.com/sokcuri/hdTrans/issues/858)) ([1abdcf1](https://github.com/sokcuri/hdTrans/commit/1abdcf11a8e91de800053afebe765023e8657112))
* **word:** keep name entries alive in the split lattice and drop the shadow log switch ([#902](https://github.com/sokcuri/hdTrans/issues/902)) ([d87794f](https://github.com/sokcuri/hdTrans/commit/d87794f131feca84cf4a5b349bf4bb3b42f85859))
* **word:** read an unknown katakana run whole, not as a name and short words inside it ([#876](https://github.com/sokcuri/hdTrans/issues/876)) ([fc420e0](https://github.com/sokcuri/hdTrans/commit/fc420e09d29e7d58d427e1b871a31832234e142e))
* **word:** read kanji adjectival-noun stems before とか, が, を and の from the stem ([#900](https://github.com/sokcuri/hdTrans/issues/900)) ([f0db907](https://github.com/sokcuri/hdTrans/commit/f0db907b8a9127e042227122571b089f934721bd))


### Performance Improvements

* **constructions:** find each family's candidate words by index instead of trying every word ([#870](https://github.com/sokcuri/hdTrans/issues/870)) ([28cc8b4](https://github.com/sokcuri/hdTrans/commit/28cc8b4bcfefb32bb88a0140952130e615ec7e65))
* **names:** test a nickname's start as a person before reading the kana before it ([#872](https://github.com/sokcuri/hdTrans/issues/872)) ([42d61fa](https://github.com/sokcuri/hdTrans/commit/42d61fa671f6da7a0ad49186c68cb5ffe1707f60))
* **packs:** read the end of the sentence only as far as a final= value reaches ([#871](https://github.com/sokcuri/hdTrans/issues/871)) ([ea8ca80](https://github.com/sokcuri/hdTrans/commit/ea8ca80ee9ee8b551cd2c1afbf50719be7dfe416))
* **pipeline:** read a drawn sound said again and again in linear time ([#869](https://github.com/sokcuri/hdTrans/issues/869)) ([2ca019f](https://github.com/sokcuri/hdTrans/commit/2ca019f392d1b6e75294228ec636ffdaa4b5375f))
* **pipeline:** read kana runs before a nickname ending in linear time ([#862](https://github.com/sokcuri/hdTrans/issues/862)) ([df402ca](https://github.com/sokcuri/hdTrans/commit/df402ca398650b9212ae86e6a8aca4eb830b0f98))
* **pipeline:** test the forms of western speech before looking back over the clause ([#867](https://github.com/sokcuri/hdTrans/issues/867)) ([3b5fb3e](https://github.com/sokcuri/hdTrans/commit/3b5fb3ec9e90f865092e798095a8e896bac42378))
* **word:** insert words from the chain's tail and stop width checks early on long lines ([#865](https://github.com/sokcuri/hdTrans/issues/865)) ([e231c1f](https://github.com/sokcuri/hdTrans/commit/e231c1f7a44f5e5b119443e3844ac30a3093f8dc))
* **word:** walk back to a question word and read quote depth in linear time ([#873](https://github.com/sokcuri/hdTrans/issues/873)) ([eedf8f9](https://github.com/sokcuri/hdTrans/commit/eedf8f983e39c59631506c8d9ac24de452c12444))
* **word:** walk each run of copies once per construction pass ([#866](https://github.com/sokcuri/hdTrans/issues/866)) ([4c71258](https://github.com/sokcuri/hdTrans/commit/4c712589f168a03a0dbb9da38f919a7d97547b70))

## [0.9.6](https://github.com/sokcuri/hdTrans/compare/v0.9.5...v0.9.6) (2026-11-19)


### Bug Fixes

* **dialect:** read Kansai や, すん, てまう, western んよ, archaic 也 and ですぞ, のよさ as standard endings ([#835](https://github.com/sokcuri/hdTrans/issues/835)) ([5c644f3](https://github.com/sokcuri/hdTrans/commit/5c644f36b4286ff563bcdd49f844789cde00d954))
* **dict:** count 1セット 2セット, read ご存じ as 알고 계시다 and ご存じない as 모르시다, お茶が入る, 涙をためる, ちゃったし, んち and ドジ as 실수 ([#817](https://github.com/sokcuri/hdTrans/issues/817)) ([81789ae](https://github.com/sokcuri/hdTrans/commit/81789ae51f6400768ba26394f19e2bc109df9f23))
* **dict:** read missing compounds, kana nouns and verbs as one word ([#831](https://github.com/sokcuri/hdTrans/issues/831)) ([e996f80](https://github.com/sokcuri/hdTrans/commit/e996f80fa677f829c07bf0bead71bd3f5091ea23))
* **dict:** read はねる a person as 치다, kana はねる as 뛰다, and 見せられる as 보게 되다 ([#823](https://github.com/sokcuri/hdTrans/issues/823)) ([2a28aae](https://github.com/sokcuri/hdTrans/commit/2a28aae2277e970709b644dd259ffdb431227c76))
* **dict:** read もういいって as 됐다니까, この曲って as 곡, 何周 as 몇 바퀴, 何でできてる and ナン, 南子 ([#847](https://github.com/sokcuri/hdTrans/issues/847)) ([4cd72ee](https://github.com/sokcuri/hdTrans/commit/4cd72ee7d67b732e84ce7c8bf59c5da2e0947adc))
* **dict:** read 何周する as 몇 바퀴 돌다 ([#853](https://github.com/sokcuri/hdTrans/issues/853)) ([df93c8b](https://github.com/sokcuri/hdTrans/commit/df93c8b191d1fb77151d4439bbdf9b5047d08719))
* **grammar:** read line-final のか as a question, predicate じゃないのよ as 잖아, echo って as (이)라니 ([#833](https://github.com/sokcuri/hdTrans/issues/833)) ([8f5feda](https://github.com/sokcuri/hdTrans/commit/8f5feda7c9df28ff31eba9e61a3eb3520285033e))
* **grammar:** read V-たそばから as -자마자, a speech-line だろうが as -잖아, a particle before a longer kana noun, 笑われる and 立てない ([#816](https://github.com/sokcuri/hdTrans/issues/816)) ([c188730](https://github.com/sokcuri/hdTrans/commit/c188730cdbcbfd9542c1f7b400a61704bd7d231b))
* **grammar:** read V+な with an exclaiming cue as 네, わけない after a predicate as 리가 없다, foreseeing さ as -ㄹ 거야, 先〜てる as 있을게 ([#837](https://github.com/sokcuri/hdTrans/issues/837)) ([9ea8fb1](https://github.com/sokcuri/hdTrans/commit/9ea8fb1bf29d5bb152b3ba3a9bf7772aa98e66d8))
* **grammar:** read って何 at the end as (이)가 뭐야 and after a clause as -다니 뭐야 ([#825](https://github.com/sokcuri/hdTrans/issues/825)) ([be81723](https://github.com/sokcuri/hdTrans/commit/be817230cf6ac283d6898b2344ad6e713a2f19da))
* **grammar:** read なんなのですか, 何なのです and なんっすか forms as 무엇 questions ([#845](https://github.com/sokcuri/hdTrans/issues/845)) ([0aead42](https://github.com/sokcuri/hdTrans/commit/0aead4258ad8d8e798818726256437f100366ae8))
* **grammar:** space 그게 뭐야 and read これって before a bare 何 as 이게 ([#830](https://github.com/sokcuri/hdTrans/issues/830)) ([bbd9ecc](https://github.com/sokcuri/hdTrans/commit/bbd9ecc634e3b4fd35f56849c0c990e1db49315a))
* **kana:** read a particle before a hiragana word, and kana nouns spelled like verbs as nouns before case particles ([#838](https://github.com/sokcuri/hdTrans/issues/838)) ([f2465a4](https://github.com/sokcuri/hdTrans/commit/f2465a4310ebdbe698e4070812099981876e6eda))
* **kana:** read hiragana spellings of everyday verbs as the verb ([#834](https://github.com/sokcuri/hdTrans/issues/834)) ([7d43eb2](https://github.com/sokcuri/hdTrans/commit/7d43eb25485352a35852117e3d23ab1245ec4f36))
* **katakana:** read a verb written whole in katakana as the verb, and a drawn ええ after a te form as the te form ([#824](https://github.com/sokcuri/hdTrans/issues/824)) ([9d8bd95](https://github.com/sokcuri/hdTrans/commit/9d8bd95317823024060c8568251737cf4ba37d31))
* **layout:** write a time noun apart from the noun after it ([#826](https://github.com/sokcuri/hdTrans/issues/826)) ([c20a99e](https://github.com/sokcuri/hdTrans/commit/c20a99e68216f290d2ea059759f76c0075b34099))
* **names:** carry names a document proves to their other lines, kana spellings and name boxes ([#836](https://github.com/sokcuri/hdTrans/issues/836)) ([9f652ec](https://github.com/sokcuri/hdTrans/commit/9f652ec50ba63e19bb990a5c543755a97c2a1248))
* **names:** read a name box's one-kanji or unknown kanji name as a name ([#842](https://github.com/sokcuri/hdTrans/issues/842)) ([2270679](https://github.com/sokcuri/hdTrans/commit/22706792478ba01c81d1da9c59ce933614536834))
* **names:** read kanji names as names before person verbs from lemma classes ([#820](https://github.com/sokcuri/hdTrans/issues/820)) ([c91caf1](https://github.com/sokcuri/hdTrans/commit/c91caf155788f8c3a4a3fae2a745d2c25907af18))
* **names:** read kanji names in pairs, calls and later lines of a document ([#828](https://github.com/sokcuri/hdTrans/issues/828)) ([f533686](https://github.com/sokcuri/hdTrans/commit/f533686b941ddfc2eadff1b1cb57a6718c843463))
* **normalize:** read a separate voiced mark as voicing or as strain ([#818](https://github.com/sokcuri/hdTrans/issues/818)) ([8442a7e](https://github.com/sokcuri/hdTrans/commit/8442a7e4e974b4dd774ce0f519f259685d04e858))
* **packs:** count names and nouns before an honorific as [@person](https://github.com/person) in frame atoms ([#829](https://github.com/sokcuri/hdTrans/issues/829)) ([3d4912a](https://github.com/sokcuri/hdTrans/commit/3d4912a9bd71f4d636dad3cd124044350d424ca1))
* **packs:** read verb senses by argument class, with names as persons ([#841](https://github.com/sokcuri/hdTrans/issues/841)) ([0543cbd](https://github.com/sokcuri/hdTrans/commit/0543cbd81c7fcf94edb7b74897facb4fe0ae3aef))
* **register:** drop -시- on くれる questions whose giver is a third person ([#852](https://github.com/sokcuri/hdTrans/issues/852)) ([0001006](https://github.com/sokcuri/hdTrans/commit/00010061cf6662a8923b3e2b2d7decde02bb2c2f))
* **register:** hold only wills and calls, write ? on questions asked by their ending; read 貸します, 今日は, 同様, 左様, うち ([#851](https://github.com/sokcuri/hdTrans/issues/851)) ([3ea7a10](https://github.com/sokcuri/hdTrans/commit/3ea7a107b44685563b318cfe61bfa0053cad020f))
* **register:** read plain quoted です/ます sentences as 해요체 ([#849](https://github.com/sokcuri/hdTrans/issues/849)) ([f04c119](https://github.com/sokcuri/hdTrans/commit/f04c1194cbd26e4d74e9011dcfd6d74369f90c70))
* **register:** write the 何ですか family as 뭐예요, 왜요, 무슨 일이세요 and 뭘까요 ([#850](https://github.com/sokcuri/hdTrans/issues/850)) ([f39e018](https://github.com/sokcuri/hdTrans/commit/f39e0186473d4d8c0f3a00cb246bad4cd450ed2d))
* **release:** write quoted polite dialogue in 해요체 and read VN names, stutters, sounds and dialect by rule ([4364ab6](https://github.com/sokcuri/hdTrans/commit/4364ab6248665c3e2453d179522b3345a54e50d9))
* **sound:** read a mimetic's naming or topic って as 이라는/이 instead of dropping it ([#846](https://github.com/sokcuri/hdTrans/issues/846)) ([9bd55e8](https://github.com/sokcuri/hdTrans/commit/9bd55e8597e3c63230a7eb27d732b94c5e4637c8))
* **sound:** read a state mimetic before a copula, の or になる as its state, and 고프다 as 고파 ([#827](https://github.com/sokcuri/hdTrans/issues/827)) ([7f0d967](https://github.com/sokcuri/hdTrans/commit/7f0d96701d24a115b975ac76b741cf27d3b28edb))
* **sound:** read state mimetics before a noun by the noun, ちやほやされる as 떠받들리다, sound senses by the verb after them ([#843](https://github.com/sokcuri/hdTrans/issues/843)) ([86b0d6f](https://github.com/sokcuri/hdTrans/commit/86b0d6f5bb3eb297d56445e2554cccf08d2e206a))
* **sound:** read stutters with small-vowel and doubled heads, なんて and なんなん alone, kana むり and 何だありゃ ([#848](https://github.com/sokcuri/hdTrans/issues/848)) ([5bdb0da](https://github.com/sokcuri/hdTrans/commit/5bdb0da933bee0bcd5df3834106ab07ffd524e12))
* **sound:** read vowel runs after a word as its drawl, でな before a final な as で + な ([#832](https://github.com/sokcuri/hdTrans/issues/832)) ([02f3b16](https://github.com/sokcuri/hdTrans/commit/02f3b1646e2a9f3cab8e8ba12d7886931d74cf72))
* **sound:** read X～X stutters, first-kana stretches, comma-spelled words, laughter before って and ゔ by sound ([#844](https://github.com/sokcuri/hdTrans/issues/844)) ([0c55bc9](https://github.com/sokcuri/hdTrans/commit/0c55bc97b5cd3ee45a78f28e6bc8fefed439a9fe))
* **sound:** write a mimetic before になる as 가 되다 without a space ([#819](https://github.com/sokcuri/hdTrans/issues/819)) ([96419a9](https://github.com/sokcuri/hdTrans/commit/96419a914f91a4a73ab38399917ac368842dd202))
* **voice:** read the suffered passive of an intransitive verb as the doer's act, dictionary られ before ながら/たまま/ている as the passive ([#840](https://github.com/sokcuri/hdTrans/issues/840)) ([e79ec20](https://github.com/sokcuri/hdTrans/commit/e79ec20b2b7add52bf18d6c9abd4be66cd93246d))
* **word:** read a bare subject before a verb and an ellipsis after と ([#822](https://github.com/sokcuri/hdTrans/issues/822)) ([f6260b6](https://github.com/sokcuri/hdTrans/commit/f6260b6c743ee74aba15e9dd1a35f5dcddf800e8))
* **words:** read 糸を引く, 皮をかぶる, 叩き込む, 打ち込む, 勝る and かぶる by their arguments ([#821](https://github.com/sokcuri/hdTrans/issues/821)) ([92cb1b2](https://github.com/sokcuri/hdTrans/commit/92cb1b23be033ebf229b89d08f47f7650b96f94a))

## [0.9.5](https://github.com/sokcuri/hdTrans/compare/v0.9.4...v0.9.5) (2026-11-09)


### Bug Fixes

* **dict:** read common game and VN verbs, loanwords and idioms in today's Korean, part 2 ([#793](https://github.com/sokcuri/hdTrans/issues/793)) ([3a0b9e8](https://github.com/sokcuri/hdTrans/commit/3a0b9e86526b8227140d9ce16a9a955d0eb9c78e))
* **dict:** read dated or wrong default glosses of common game and VN words, part 1 ([#787](https://github.com/sokcuri/hdTrans/issues/787)) ([4a89311](https://github.com/sokcuri/hdTrans/commit/4a89311436af1020de23242c95cee0b77e0dc829))
* **dict:** read everyday words of captions by their usual Korean ([#798](https://github.com/sokcuri/hdTrans/issues/798)) ([4b35172](https://github.com/sokcuri/hdTrans/commit/4b35172532f5b93cdd5bca7b89fda7cb050c3203))
* **dict:** read food words of captions by the words Korean food writing uses ([#797](https://github.com/sokcuri/hdTrans/issues/797)) ([979d8f8](https://github.com/sokcuri/hdTrans/commit/979d8f8360ed84b9c4fe210050de1564db005ffd))
* **dict:** read katakana idioms (ゴマをする, サバを読む, ネコをかぶる, ハッパをかける), 年の瀬 as 연말, 新幹線 as 신칸센 and other novel words by their usual sense ([#801](https://github.com/sokcuri/hdTrans/issues/801)) ([09a3d9e](https://github.com/sokcuri/hdTrans/commit/09a3d9ea47aa155fe8a405b1336050c85b8fedde))
* **dict:** read news, weather and politics words of captions by their current Korean ([#788](https://github.com/sokcuri/hdTrans/issues/788)) ([35da59a](https://github.com/sokcuri/hdTrans/commit/35da59a3ceecdb2011c9b4931364f11658db1c1d))
* **dict:** read sports words of captions as Korean broadcasts say them and write loanwords in their familiar spelling ([#791](https://github.com/sokcuri/hdTrans/issues/791)) ([a6fb407](https://github.com/sokcuri/hdTrans/commit/a6fb40730eaead210a89906635126f7b494714e7))
* **dict:** read stative Sino する nouns as adjectives, お昼寝する as 낮잠 자다, きさまら as 네놈들 and ていたんだ like ていた ([#795](https://github.com/sokcuri/hdTrans/issues/795)) ([f70d39d](https://github.com/sokcuri/hdTrans/commit/f70d39dabf3fe142deaf73f603195fa77c0cad47))
* **dict:** read 洗い物 as 설거지, 侮る as 얕보다, 大盛り as 곱빼기, 仕方あるまい as 어쩔 수 없겠지 and other novel words by their usual sense ([#786](https://github.com/sokcuri/hdTrans/issues/786)) ([15a4cc5](https://github.com/sokcuri/hdTrans/commit/15a4cc58dbf5e554064b0b20a9335a9cc95cd89a))
* **dict:** read 流れ着く as 밀려오다, 寝込む as 앓아눕다, 物知り as 척척박사, 新メンバー as 새 멤버 and other novel words by their usual sense ([#792](https://github.com/sokcuri/hdTrans/issues/792)) ([ce5c458](https://github.com/sokcuri/hdTrans/commit/ce5c458cab3e59567c164b42a18bd52f52e7ad85))
* **dict:** read 笑う as 웃다 after a face or a look, 후들거리다 only after legs, and 一月 after a year as 1월 ([#803](https://github.com/sokcuri/hdTrans/issues/803)) ([ede7fb8](https://github.com/sokcuri/hdTrans/commit/ede7fb87770924f383478705db6ce6a6d0386b04))
* **grammar:** keep -어 before auxiliaries after rows that pick -고, and conjugate 담다 and 머금다 as verbs ([#799](https://github.com/sokcuri/hdTrans/issues/799)) ([3c07275](https://github.com/sokcuri/hdTrans/commit/3c07275868f61ef81fc92babac282d74f8af4d08))
* **grammar:** keep the potential of a common す verb before a contracted ている, and read a lexical causative す verb as itself in every form ([#783](https://github.com/sokcuri/hdTrans/issues/783)) ([3e03edb](https://github.com/sokcuri/hdTrans/commit/3e03edb491bb1d362a7b11740f76ed040390b5fd))
* **grammar:** read a potential's てはいない in the present and てはいません as 수는 없습니다, and 遊ばせる with a person as 놀게 하다 ([#785](https://github.com/sokcuri/hdTrans/issues/785)) ([f722c0b](https://github.com/sokcuri/hdTrans/commit/f722c0b894beb3ab9718c5248a129e68ad99ed3f))
* **grammar:** read a す verb's せ before ながら as the verb, and a potential's てはいる as 수는 있다 ([#784](https://github.com/sokcuri/hdTrans/issues/784)) ([61e6ec1](https://github.com/sokcuri/hdTrans/commit/61e6ec178ff4d40b052598ebbe3cf175e40fae80))
* **grammar:** read Kansai requests, んといて, final で and ひん negatives as standard forms ([#808](https://github.com/sokcuri/hdTrans/issues/808)) ([6755289](https://github.com/sokcuri/hdTrans/commit/6755289f576f88144e4a5ea9550082332b4fc414))
* **grammar:** read the している of a change that leaves a state as 되어 있다, and the に before a 並ぶ of equals as (와)과 ([#794](https://github.com/sokcuri/hdTrans/issues/794)) ([d7a1e77](https://github.com/sokcuri/hdTrans/commit/d7a1e77aad30e654ad8745398de6cf1e08918018))
* **grammar:** read the てはいる and てはいない of できる and other 할 수 있다 words, 分かってはいない as 알지는 못하다, 共 after a person as 들, and 起こす an animal as 깨우다 ([#789](https://github.com/sokcuri/hdTrans/issues/789)) ([f7aefa4](https://github.com/sokcuri/hdTrans/commit/f7aefa43a9ac9d90ddda84b760be112268703178))
* **grammar:** read 言う after a て-form as 말하다, 담다 before a noun by its verb, and a Vてみ before んな as みんな ([#804](https://github.com/sokcuri/hdTrans/issues/804)) ([9ed1a27](https://github.com/sokcuri/hdTrans/commit/9ed1a275f8ecd995dcdeb7ae152e235c774218f2))
* **names:** name a common word only on its evidence: status windows, one-off cues and same-reading rubies rename no other line ([#790](https://github.com/sokcuri/hdTrans/issues/790)) ([581dafe](https://github.com/sokcuri/hdTrans/commit/581dafe385acb2b1fa2302ba53c7a7cc645eaf11))
* **names:** transliterate kana speaker labels in captions ([#807](https://github.com/sokcuri/hdTrans/issues/807)) ([3de0a72](https://github.com/sokcuri/hdTrans/commit/3de0a72dec87256f9e710a9aabb7b10bfe8efbc6))
* **numbers:** read a katakana コ alone after a number as the counter 個 ([#809](https://github.com/sokcuri/hdTrans/issues/809)) ([0cb3bd4](https://github.com/sokcuri/hdTrans/commit/0cb3bd4ba1766dd14e4cfae4af1912617d210304))
* **output:** keep a katakana word a collocation row read and left empty from being read again by sound ([#796](https://github.com/sokcuri/hdTrans/issues/796)) ([7aa4cc9](https://github.com/sokcuri/hdTrans/commit/7aa4cc95f84e11735da65d2f2cc89f17c929b67e))
* **output:** read an unknown hiragana word after a typed space or a katakana word by sound, and keep a kanji in parentheses that is no reading ([#802](https://github.com/sokcuri/hdTrans/issues/802)) ([fb8e8d7](https://github.com/sokcuri/hdTrans/commit/fb8e8d7746a34070b71ebd049d0d8301efcee56d))
* **output:** space a noun after a typed space past an empty お, and join a number after a counted katakana word to the next word ([#800](https://github.com/sokcuri/hdTrans/issues/800)) ([4503dc7](https://github.com/sokcuri/hdTrans/commit/4503dc7440d9b6c929537b68132198931a4846cf))
* **release:** stop common words becoming names in documents and fix dialect, dates, stretched words and caption labels ([06092cc](https://github.com/sokcuri/hdTrans/commit/06092ccf70365d1cd2ed8ec6eef279360bcf7d6c))
* **sound:** read a word split by a ～ or a small vowel inside it as that word ([#806](https://github.com/sokcuri/hdTrans/issues/806)) ([fe0ddec](https://github.com/sokcuri/hdTrans/commit/fe0ddeca8979e5218a06ff1df670ef7ea8ae238e))

## [0.9.4](https://github.com/sokcuri/hdTrans/compare/v0.9.3...v0.9.4) (2026-11-08)


### Features

* **web:** light the maximize button blue when a card is maximized, and add a light/dark theme switch ([#718](https://github.com/sokcuri/hdTrans/issues/718)) ([29c80e3](https://github.com/sokcuri/hdTrans/commit/29c80e3d53f745876fda7662727be1da85d5e281))


### Bug Fixes

* **analysis:** read hiragana words whole and add kana spellings of common words ([#756](https://github.com/sokcuri/hdTrans/issues/756)) ([32d97c0](https://github.com/sokcuri/hdTrans/commit/32d97c046fd77852a62eb6c78d5d3414ed64e40e))
* **analysis:** read い after a stem or て-form without doubling 있다 ([#746](https://github.com/sokcuri/hdTrans/issues/746)) ([7f23160](https://github.com/sokcuri/hdTrans/commit/7f2316024c0e595c49ba1d05f5dd29fd96f10d54))
* **analysis:** split a kanji run by the cover with the fewest words, and read a verb stem before a case particle as -기 ([#771](https://github.com/sokcuri/hdTrans/issues/771)) ([7f80347](https://github.com/sokcuri/hdTrans/commit/7f80347f315c3c197103477f15201fff4916b70e))
* **analysis:** split words that swallowed a particle or an ending ([#729](https://github.com/sokcuri/hdTrans/issues/729)) ([32d5140](https://github.com/sokcuri/hdTrans/commit/32d5140e7dd1dfd479201e489e987d82cd7d0f44))
* **dict:** keep pronoun kanji out of the Sino-pair reading and read native compounds by row ([#719](https://github.com/sokcuri/hdTrans/issues/719)) ([51c65d5](https://github.com/sokcuri/hdTrans/commit/51c65d553da0f96ecf893abd012247b06b262234))
* **dict:** read bare literary colors, color tinges and drawn-out exclamations ([#763](https://github.com/sokcuri/hdTrans/issues/763)) ([ba8c60a](https://github.com/sokcuri/hdTrans/commit/ba8c60a326bced162138e7030549f9272e9981d1))
* **dict:** read casual 用 as 볼일, 関わる with a person as 관계를 맺다 or 엮이다, こちらを向く as 돌아보다, and お節介 left behind or put upon as 남기다 and 오지랖을 부리다 ([#752](https://github.com/sokcuri/hdTrans/issues/752)) ([d79a00e](https://github.com/sokcuri/hdTrans/commit/d79a00e6ee96a509d9d46907c31125aa5ad6d57a))
* **dict:** read color words as familiar Korean colors and drop 의 after them ([#731](https://github.com/sokcuri/hdTrans/issues/731)) ([9ba3391](https://github.com/sokcuri/hdTrans/commit/9ba339108d9470a805b3a01b38367fa5fad5d42a))
* **dict:** read common words by their usual sense, 大体 by its place, and kana いいわけ before a predicate as いい + わけ ([#717](https://github.com/sokcuri/hdTrans/issues/717)) ([0ab4694](https://github.com/sokcuri/hdTrans/commit/0ab46945e2507a349f8b23f809bf8b1a59c8db21))
* **dict:** read dishes being served, seasonal food, ふんだんに and ただいま's promise, and 野菜 in price and farming as 채소 ([#743](https://github.com/sokcuri/hdTrans/issues/743)) ([ba2aa6f](https://github.com/sokcuri/hdTrans/commit/ba2aa6ff73399cb3f626edd48bbaa2ce8a3193f5))
* **dict:** read news words by their news sense: 疑い 혐의, 出所 출소, 明らかにする 밝히다, Nのあおり 여파, 制する 제패하다 ([#740](https://github.com/sokcuri/hdTrans/issues/740)) ([8526007](https://github.com/sokcuri/hdTrans/commit/85260074d6ef24f4f8fb7a526259d0fc5e4c14c8))
* **dict:** read set phrases like 引けはとらない, 這う這うの体で, それに引き換え and words like 墓じまい, 語り口, 迷走 by their usual sense ([#759](https://github.com/sokcuri/hdTrans/issues/759)) ([899c7fc](https://github.com/sokcuri/hdTrans/commit/899c7fc77f581e21af778e014b5960436844909a))
* **dict:** read あり and なし before a copula as verdicts and write the 안 되다 of a prohibition apart ([#735](https://github.com/sokcuri/hdTrans/issues/735)) ([9b2b2e2](https://github.com/sokcuri/hdTrans/commit/9b2b2e2e106f1231e7898e0e951a5c04ed33c6fa))
* **dict:** read お試し and 試してみる by what is tried, in every form of the request ([#736](https://github.com/sokcuri/hdTrans/issues/736)) ([8b18c3e](https://github.com/sokcuri/hdTrans/commit/8b18c3e2956406021a6965801edac0c06f727c92))
* **dict:** read せき込む, 解き放つ, 中々 before a negative, めちゃくちゃだ and other common words by their usual sense, and 吸う, 抱える, 掴む, 就く by their arguments ([#748](https://github.com/sokcuri/hdTrans/issues/748)) ([4e3236d](https://github.com/sokcuri/hdTrans/commit/4e3236d4a5788708c162cb74cce8c924d5ca937b))
* **dict:** read まし as 낫다, and a linking 目指して as 향해 toward a place or 목표로 ([#723](https://github.com/sokcuri/hdTrans/issues/723)) ([9fe09df](https://github.com/sokcuri/hdTrans/commit/9fe09df7131d6d01892d03a6528a39d7735171ca))
* **dict:** read を巡る over a point at issue as 둘러싸다, and 持つ after a counted span as 버티다 ([#744](https://github.com/sokcuri/hdTrans/issues/744)) ([9d2213d](https://github.com/sokcuri/hdTrans/commit/9d2213d26562dd0583d9d98d813cb8479fcbd334))
* **dict:** read 伸びる by its subject, 指先 as 손끝, and a noun of shape before に as the manner ([#726](https://github.com/sokcuri/hdTrans/issues/726)) ([9ea16d4](https://github.com/sokcuri/hdTrans/commit/9ea16d4a0d4db5421f67010240eca0124869236d))
* **dict:** read 何 before a counter as 몇 with its unit ([#739](https://github.com/sokcuri/hdTrans/issues/739)) ([924512c](https://github.com/sokcuri/hdTrans/commit/924512cf8f77607d9a857f22f70fa8ccb5f6f336))
* **dict:** read 倒壊, 英名, 輩, かすめる, 振り込む and other common words by their usual sense, and 寝返る, 結ぶ, 噴き出す, 沈む by their arguments ([#745](https://github.com/sokcuri/hdTrans/issues/745)) ([31aee6d](https://github.com/sokcuri/hdTrans/commit/31aee6d4790a205132b1e38b3d4fca49792c72af))
* **dict:** read 働く a misdeed as 저지르다, kana とる like 取る, 好きに before a verb as 마음대로, and other common words by their usual sense ([#751](https://github.com/sokcuri/hdTrans/issues/751)) ([a0ebe88](https://github.com/sokcuri/hdTrans/commit/a0ebe886ca8ae8928210813538c20745b70fc957))
* **dict:** read 出す, 立てる, 付き合う, 済む, 抜く, 回す and そろって by their arguments, and compounds in 回す, 返す, 切る and 立てる as one verb ([#734](https://github.com/sokcuri/hdTrans/issues/734)) ([e404265](https://github.com/sokcuri/hdTrans/commit/e40426542c3fbdf878b48496c6bd1391b1549f84))
* **dict:** read 別に as 딱히, 湧く by its subject, and 豆知識 and 個体差 as 토막 상식 and 개체 차이 ([#722](https://github.com/sokcuri/hdTrans/issues/722)) ([1fa3415](https://github.com/sokcuri/hdTrans/commit/1fa3415fb0a9d8613491822bd8db5b0d7a8f6e1d))
* **dict:** read 別に before a negated verb as 딱히, not the degree 별로 ([#766](https://github.com/sokcuri/hdTrans/issues/766)) ([d706778](https://github.com/sokcuri/hdTrans/commit/d7067783736f9cec3b4facf5881b79190fdb1af4))
* **dict:** read 居心地が悪い of a situation as 마음이 불편하다, 言い渡す by its object, and 酸素を求める as 갈구하다 ([#750](https://github.com/sokcuri/hdTrans/issues/750)) ([73f707e](https://github.com/sokcuri/hdTrans/commit/73f707e91e90539de0309352f387e90d2fe7f301))
* **dict:** read 店 standing alone as 가게, and read no kanji noun as a suffix after a modifier ending in の ([#737](https://github.com/sokcuri/hdTrans/issues/737)) ([bf42d70](https://github.com/sokcuri/hdTrans/commit/bf42d70cc35b4d715b5c464a6406e7808ec851b2))
* **dict:** read 彷彿させる, 張り合いがない, 上振れリスク, 紙巻きたばこ and other words by their usual sense ([#764](https://github.com/sokcuri/hdTrans/issues/764)) ([91b4265](https://github.com/sokcuri/hdTrans/commit/91b426559abce1029fcff6281083d876a8efd169))
* **dict:** read 惚れた弱み as 반한 약점, 馴れ初めでも as 계기라도, and 試してみる with a method as 시도해 보다 ([#773](https://github.com/sokcuri/hdTrans/issues/773)) ([69db2e6](https://github.com/sokcuri/hdTrans/commit/69db2e678b11830492342575dd951708cec1bf5f))
* **dict:** read 方 after an honorific modifier as 분 and お試しください as 사용해 보세요 ([#721](https://github.com/sokcuri/hdTrans/issues/721)) ([0e60d3f](https://github.com/sokcuri/hdTrans/commit/0e60d3f2a77d6ed51fd5f13c5865e6bf637748c6))
* **dict:** read 曰く after a person as 말로는, keep a spaced 왈 before a quote or in classical lines ([#730](https://github.com/sokcuri/hdTrans/issues/730)) ([11bf6bf](https://github.com/sokcuri/hdTrans/commit/11bf6bfb562a2aae18f18101725a4330989ab96d))
* **dict:** write a determiner gloss apart from its noun, and read kanji 何の為に like 何のために ([#725](https://github.com/sokcuri/hdTrans/issues/725)) ([24e10a8](https://github.com/sokcuri/hdTrans/commit/24e10a8c41540bb6a77c89328995591dab5239db))
* **grammar:** cover every form of と行こう and the course reading ([#724](https://github.com/sokcuri/hdTrans/issues/724)) ([e7aa686](https://github.com/sokcuri/hdTrans/commit/e7aa6868f23352e36d4f9cafc5b25ece31c19b33))
* **grammar:** join food nouns, mimetics and clause-opening adjectives as Korean does ([#738](https://github.com/sokcuri/hdTrans/issues/738)) ([8845a04](https://github.com/sokcuri/hdTrans/commit/8845a043a883ee5d9a21bfd7342b21f74f1abd2e))
* **grammar:** read a question word with でも before a permission as (이)든 ([#749](https://github.com/sokcuri/hdTrans/issues/749)) ([94248cf](https://github.com/sokcuri/hdTrans/commit/94248cfd5c95e75eea513a41cc56600548a7c88f))
* **grammar:** read a verbal noun before と行こう as doing it ([#720](https://github.com/sokcuri/hdTrans/issues/720)) ([5ca9d0a](https://github.com/sokcuri/hdTrans/commit/5ca9d0aef0d0d8faf18667626e605d1ab4bad927))
* **grammar:** read a verbal noun と行こう after a goal as 하러 가다 ([#775](https://github.com/sokcuri/hdTrans/issues/775)) ([70c6024](https://github.com/sokcuri/hdTrans/commit/70c602454ed4bef206911e0d44301e6b0acf66e2))
* **grammar:** read a 가다 motion verb before てくる as its 오다 compound ([#760](https://github.com/sokcuri/hdTrans/issues/760)) ([771970c](https://github.com/sokcuri/hdTrans/commit/771970c917c55f21536616daa0b9a355b7f552ac))
* **grammar:** read narrative こうして as 이렇게 and join Korean compound verbs of motion ([#733](https://github.com/sokcuri/hdTrans/issues/733)) ([b59a395](https://github.com/sokcuri/hdTrans/commit/b59a395ec9fe6e642e0f1846a872dd573e629ed0))
* **grammar:** read the せ of a す verb before a going-on て form as the verb, and e-stem partners as their own verbs ([#755](https://github.com/sokcuri/hdTrans/issues/755)) ([4f08af9](https://github.com/sokcuri/hdTrans/commit/4f08af971bdb960bd235d9ea36f318eb47e28a4d))
* **grammar:** read ない内に and ぬうちに as -기(도) 전에 ([#757](https://github.com/sokcuri/hdTrans/issues/757)) ([7960788](https://github.com/sokcuri/hdTrans/commit/796078841d4ee75a1a1f9fe8094d69498d60a592))
* **grammar:** read 有り, なし and 付き after a noun as labels and て損はない as -어서 손해 볼 것 없다 ([#727](https://github.com/sokcuri/hdTrans/issues/727)) ([cefb6c4](https://github.com/sokcuri/hdTrans/commit/cefb6c440cf054052920b116c7bcda66df5fbce6))
* **grammar:** read 気味 as 기미가 있다, てもみない as -어 보지도 않다, とは before a verb of thinking as -ㄹ 줄은, and other novel constructions ([#732](https://github.com/sokcuri/hdTrans/issues/732)) ([9a5c40a](https://github.com/sokcuri/hdTrans/commit/9a5c40a35f33c5f6a7516d36cdf372106738d352))
* **honorific:** read お + stem with okurigana, お + stem + ください, honorific verbal nouns and a plain いただける, くださる asked as the honorific forms ([#742](https://github.com/sokcuri/hdTrans/issues/742)) ([ff0499d](https://github.com/sokcuri/hdTrans/commit/ff0499d4fc0c3f54fec5111c702f1bc85931705c))
* **mood:** read a finished change in てるの and していない as the past, てない before a final particle as the past, a verb negative before と as 는다고, and the call なあ ([#753](https://github.com/sokcuri/hdTrans/issues/753)) ([9cb7eb3](https://github.com/sokcuri/hdTrans/commit/9cb7eb39f8ae44110b25a216ea2657e921db6f3e))
* **mood:** read ないで before くれる, くださる, ちょうだい, いただける and もらえる as 지 말아 when asked and 지 않아 when done, and あまり before a prohibition as 너무 ([#728](https://github.com/sokcuri/hdTrans/issues/728)) ([42e0192](https://github.com/sokcuri/hdTrans/commit/42e019290e507449ffe22fa4e08c21518b3d7933))
* **names:** read a lone katakana name as the name, not as katakana speech, and write translated katakana rows by their sound ([#758](https://github.com/sokcuri/hdTrans/issues/758)) ([1109f54](https://github.com/sokcuri/hdTrans/commit/1109f54ee360c48d12d9caa69a0a6d058bc302bc))
* **names:** write first-person pronouns apart, read common-word surnames, spaced full names and lone one-kanji names as names, and drop 님 after organizations ([#779](https://github.com/sokcuri/hdTrans/issues/779)) ([6cfc944](https://github.com/sokcuri/hdTrans/commit/6cfc94452680f10484245abda529e84700b854e8))
* **normalize:** read rough contracted and slurred spoken forms as the standard forms they stand for ([#762](https://github.com/sokcuri/hdTrans/issues/762)) ([42643ab](https://github.com/sokcuri/hdTrans/commit/42643ab1d516e65c4be8a732894534b073f1b86e))
* **normalize:** read the quoting って before ん as っていうんだ, not a contracted ている ([#776](https://github.com/sokcuri/hdTrans/issues/776)) ([f83c6c0](https://github.com/sokcuri/hdTrans/commit/f83c6c032d674530ef703b336d6c789f7ad07ec4))
* **output:** write a reread word span whole when its new Korean is shorter than its source ([#761](https://github.com/sokcuri/hdTrans/issues/761)) ([1fc7aac](https://github.com/sokcuri/hdTrans/commit/1fc7aacc49052b9c7aae1df42ec748de4c0c640e))
* **phrase:** read 寄ってくる as 다가오다 like 近づいてくる ([#768](https://github.com/sokcuri/hdTrans/issues/768)) ([7400fa5](https://github.com/sokcuri/hdTrans/commit/7400fa5e9736c31dc2433807f7bb2cf8cc9d597f))
* **release:** read passives, request endings, verb aspect, hiragana words, colors and lengthened sounds by rule ([eb2ac8f](https://github.com/sokcuri/hdTrans/commit/eb2ac8f88baf8b041a545111983f786fa41f9990))
* **rules:** read a counter only after a number ([#716](https://github.com/sokcuri/hdTrans/issues/716)) ([f6333d9](https://github.com/sokcuri/hdTrans/commit/f6333d94694eda58d1fa799ddb8912073ccec16e))
* **sound:** give mimetic words their usual sense, and let the word after a mimetic pick between its sound and its manner ([#747](https://github.com/sokcuri/hdTrans/issues/747)) ([f95303e](https://github.com/sokcuri/hdTrans/commit/f95303e30388e1bad17f48adace620713f760a4f))
* **sound:** read scream runs, cries and drawn demonstratives as sounds ([#770](https://github.com/sokcuri/hdTrans/issues/770)) ([e3a0d01](https://github.com/sokcuri/hdTrans/commit/e3a0d01f67fcb2a476358b7c568aec9e2a4cf721))
* **sound:** read さくさく before a verb of going on as 척척 now that a shorter span reading writes whole ([#765](https://github.com/sokcuri/hdTrans/issues/765)) ([3522544](https://github.com/sokcuri/hdTrans/commit/352254412f903f8f0db9a10ba4c329a6357237bd))
* **sound:** write a ー run after a noun or particle in narration as a dash ([#774](https://github.com/sokcuri/hdTrans/issues/774)) ([d25d01e](https://github.com/sokcuri/hdTrans/commit/d25d01ebeaec1558d3706048e65ddeb5f30bb9f0))
* **sound:** write long stretches as repeated vowels and never as ~~ or -- ([#754](https://github.com/sokcuri/hdTrans/issues/754)) ([8c6cedc](https://github.com/sokcuri/hdTrans/commit/8c6cedc1c0f0207ffcee82c5dd2464468246ea31))
* **speech:** give a negative inner sentence of a quote the quote's level, read a lady's polite quote as 해요, and read ええ, わたくし, a closing ので and a recall じゃなかった by the speech level ([#769](https://github.com/sokcuri/hdTrans/issues/769)) ([026880a](https://github.com/sokcuri/hdTrans/commit/026880a66992daaa5dc77a915b6ca3a52c2450c3))
* **voice:** read 言われる with a person agent as 말을 듣다 in every form, を される as a passive, and 思われる with an agent as the agent's act ([#741](https://github.com/sokcuri/hdTrans/issues/741)) ([47fdee3](https://github.com/sokcuri/hdTrans/commit/47fdee315a2dfb9b57250188befe08958df3fae0))

## [0.9.3](https://github.com/sokcuri/hdTrans/compare/v0.9.2...v0.9.3) (2026-11-06)


### Features

* **packs:** read a dictionary idiom whose words a space, an adverb or a dropped particle split ([#691](https://github.com/sokcuri/hdTrans/issues/691)) ([7ab713b](https://github.com/sokcuri/hdTrans/commit/7ab713b28f3e7b34980ce01adee7bd1964cd9f67))
* **packs:** read a greeting, a cry or a set phrase that stands alone as one utterance ([#694](https://github.com/sokcuri/hdTrans/issues/694)) ([71313ab](https://github.com/sokcuri/hdTrans/commit/71313ab9112c9848695fded062886242a89e8d19))
* **packs:** read an idiom whose noun takes a word that describes it, and 手を貸す as 돕다 ([#696](https://github.com/sokcuri/hdTrans/issues/696)) ([60948e0](https://github.com/sokcuri/hdTrans/commit/60948e021c88cda1798bb61578a8c006a5312281))
* **text:** read the endings and copulas of regional and old speech as standard Japanese ([#683](https://github.com/sokcuri/hdTrans/issues/683)) ([0cea5a7](https://github.com/sokcuri/hdTrans/commit/0cea5a74b3f699c04a795c2a2b9b5403098fd58c))


### Bug Fixes

* **dict:** pick the sense of 出る, 持つ and できる from their arguments ([#697](https://github.com/sokcuri/hdTrans/issues/697)) ([d4fea56](https://github.com/sokcuri/hdTrans/commit/d4fea5627371ae6b11494933634f10ddc87e66fe))
* **dict:** pick the sense of 取る and かける from their object ([#692](https://github.com/sokcuri/hdTrans/issues/692)) ([14175b1](https://github.com/sokcuri/hdTrans/commit/14175b1c12c600ed5c3d6284c448377a5b9abee4))
* **dict:** pick the sense of 起こす, 断る, 通る, 通す, 伸ばす and 覚える from their arguments ([#685](https://github.com/sokcuri/hdTrans/issues/685)) ([48c9b30](https://github.com/sokcuri/hdTrans/commit/48c9b3059989b211bd30e494b971efd340224206))
* **dict:** pick the sense of 返す, 回す, 切る, 引く, 落とす and 入れる from their object ([#698](https://github.com/sokcuri/hdTrans/issues/698)) ([85aa532](https://github.com/sokcuri/hdTrans/commit/85aa5327fc4679cbf9c8c8c665fd4a0fc6b3275e))
* **dict:** read kana-written and missing words by their sense ([#695](https://github.com/sokcuri/hdTrans/issues/695)) ([0d4ab64](https://github.com/sokcuri/hdTrans/commit/0d4ab6478b0b01b3eb051a05c3c064ec3634f129))
* **dict:** read アク as 거품, からこそ as -기에, 似つかわしくない as 어울리지 않는, and どうか before a space in a formal line as 부디 ([#704](https://github.com/sokcuri/hdTrans/issues/704)) ([5539eac](https://github.com/sokcuri/hdTrans/commit/5539eac1e5f8fe84891d5e129bfed32db3f279cb))
* **dict:** read 中腹 as 중턱 and 山の中腹 as 산 중턱, and check only the アク piece in the katakana-fragment cases ([#711](https://github.com/sokcuri/hdTrans/issues/711)) ([5111845](https://github.com/sokcuri/hdTrans/commit/5111845e915a2d9bcfefe49d05e95faeca326693))
* **dict:** read 聞く as 묻다 after a person or 念のため, a retorting 突っ込む as 태클을 걸다, and an evaluating いける ([#689](https://github.com/sokcuri/hdTrans/issues/689)) ([c8e4d15](https://github.com/sokcuri/hdTrans/commit/c8e4d1563728a4374356745813fa6686db364941))
* **dict:** read 行っちゃ as 行く, 空 as から, 故 as ゆえ, おそば as 곁, そのうちの as 그중 and 一行 as 한 줄 by the words around them ([#701](https://github.com/sokcuri/hdTrans/issues/701)) ([5424711](https://github.com/sokcuri/hdTrans/commit/54247110c12a3836eef0376d75a27261924f2c2e))
* **dict:** read 邪な, そこらへん, 恰も, ゴチャゴチャ, しみったれた and 逃げおおせる by their sense ([#669](https://github.com/sokcuri/hdTrans/issues/669)) ([94f8862](https://github.com/sokcuri/hdTrans/commit/94f8862b565d6c3ed4a1395875455a769d2289a3))
* **dict:** translate caption words that stayed as sounds: テメエ, キモイ, めんどい, むしる, 憑りつく, とかなんとか and others ([#668](https://github.com/sokcuri/hdTrans/issues/668)) ([e1ebbbb](https://github.com/sokcuri/hdTrans/commit/e1ebbbb9f9580e974da0b8d511afd204e888d72e))
* **grammar:** end a wish in たい before a space when the line ends in another, and read より after a point of time as 부터 ([#671](https://github.com/sokcuri/hdTrans/issues/671)) ([08c87f2](https://github.com/sokcuri/hdTrans/commit/08c87f2ede72bc702f241e9c8c3bec8d048f5685))
* **grammar:** keep V+かけていた a change in progress, read よく効くね as 잘 듣네, and stop いつもの at a particle ([#710](https://github.com/sokcuri/hdTrans/issues/710)) ([b17c1cd](https://github.com/sokcuri/hdTrans/commit/b17c1cd2c6da4ee796f102e4a93fc6745c9416e9))
* **grammar:** let the からこそ look-ahead pass a comma between nouns in the object ([#709](https://github.com/sokcuri/hdTrans/issues/709)) ([cc82dd5](https://github.com/sokcuri/hdTrans/commit/cc82dd581d42b28e35b1bab348c98c20b1bb1357))
* **grammar:** read a bare stem that ends a line as the godan imperative, and a volitional with a question word or the speaker as subject ([#686](https://github.com/sokcuri/hdTrans/issues/686)) ([391a782](https://github.com/sokcuri/hdTrans/commit/391a7826c7cbf1eef719ba847fd8c2a2ef47c817))
* **grammar:** read a contracted てく before a noun, いたい after で or に, and an old final し by the words they are ([#667](https://github.com/sokcuri/hdTrans/issues/667)) ([33560cb](https://github.com/sokcuri/hdTrans/commit/33560cbcdf197d4005fd607d5e18eaeedd528847))
* **grammar:** read a verb's てもらえない as 주지 않다, not 줄 수 없다 ([#700](https://github.com/sokcuri/hdTrans/issues/700)) ([ccb9afa](https://github.com/sokcuri/hdTrans/commit/ccb9afa96cc3a481efa3b58ca7b7e76245424b50))
* **grammar:** read V+かける by its form, rank words, よく効く and a leaving train ([#705](https://github.com/sokcuri/hdTrans/issues/705)) ([bede75b](https://github.com/sokcuri/hdTrans/commit/bede75b2a48d7b39c9bd695eb5ff090c423574f6))
* **grammar:** read と before a verb of saying as the quote -다고, and a bare てると as -고 있으면 ([#681](https://github.com/sokcuri/hdTrans/issues/681)) ([ff00874](https://github.com/sokcuri/hdTrans/commit/ff00874777dca89cd0d5d1fd88ed46e6d40a956e))
* **grammar:** read なんて/何と … だろう/でしょう ending in an adjective or a noun as an exclamation, -구나/-군요 ([#672](https://github.com/sokcuri/hdTrans/issues/672)) ([58129c1](https://github.com/sokcuri/hdTrans/commit/58129c1d3e8d0d888f281f227e4552409dfe3532))
* **mood:** conjugate 間に合わない's 늦다 as a verb, read てるんだし as ている, space 말아 줘, and keep 黙って before くれ a request ([#708](https://github.com/sokcuri/hdTrans/issues/708)) ([0766a25](https://github.com/sokcuri/hdTrans/commit/0766a25c8d21cc5fb96368a8d49e27581917b19f))
* **mood:** read a promise before a request, a bare intent in a quote, a vocative や, くれ requests and くれるな, Kansai ええん and a finished change in してる ([#706](https://github.com/sokcuri/hdTrans/issues/706)) ([5684f0b](https://github.com/sokcuri/hdTrans/commit/5684f0b3b00983cc25e0835bbc2d32fbd2b296bc))
* **mood:** test only the verb before てる, give 間に合わない's 1다 endings 1는다, keep a listed や a list, ask お急ぎですか in the present and read ないでくれて as 않아 줘서 ([#712](https://github.com/sokcuri/hdTrans/issues/712)) ([755580f](https://github.com/sokcuri/hdTrans/commit/755580fe58a967c772ccd048752d2a3a869abc59))
* **names, voice:** learn a kana name joined to a name, keep a compound's spelling, and read a seen-by passive as the watcher's act ([#707](https://github.com/sokcuri/hdTrans/issues/707)) ([6f600b8](https://github.com/sokcuri/hdTrans/commit/6f600b8c7223bed7e59a9fb40b520915351ca087))
* **names:** guess caption calls and honoured kanji names whose first kanji starts no name, and split a spaced reading before a spaced bracket ([#676](https://github.com/sokcuri/hdTrans/issues/676)) ([c1d9eff](https://github.com/sokcuri/hdTrans/commit/c1d9effb0af458f9266fa56e4588e658ff2ff761))
* **names:** read a name called alone, an old お name before an honorific, and a katakana name a Japanese word would garble ([#684](https://github.com/sokcuri/hdTrans/issues/684)) ([a4e0f65](https://github.com/sokcuri/hdTrans/commit/a4e0f65c2057a90161c2c8aee8b29b2b7b46ba14))
* **normalize:** read an old-form kanji in its new form where the new form makes a longer common word ([#673](https://github.com/sokcuri/hdTrans/issues/673)) ([84ebd76](https://github.com/sokcuri/hdTrans/commit/84ebd76fd2a81bb8528009380e64f2abc5233381))
* **normalize:** read honorific and humble forms (ておいで, てらした, お読みです, てまいる, ていかれ, ておくれ) and a stated てもらえない as the forms the dictionary reads ([#703](https://github.com/sokcuri/hdTrans/issues/703)) ([d2fca59](https://github.com/sokcuri/hdTrans/commit/d2fca59c1de134cc498b3e43d85653dec3b76edf))
* **normalize:** read spoken verb contractions as their full forms ([#682](https://github.com/sokcuri/hdTrans/issues/682)) ([8441638](https://github.com/sokcuri/hdTrans/commit/8441638e023b43a0e5e64fe618792c90ce02e3a6))
* **packs:** keep the space before a predicate utterance and the yes of ええ, and read kanji か, が and バランスがとれる right ([#699](https://github.com/sokcuri/hdTrans/issues/699)) ([18b8727](https://github.com/sokcuri/hdTrans/commit/18b87278fa2a1465c164857a79f5ddf1ec75c379))
* **release:** read dialect, request moods, verb aspect, honorifics and names by layer ([fd37a8f](https://github.com/sokcuri/hdTrans/commit/fd37a8f3321764f86fad462df6c940425f21b246))
* **segment:** compare a longer kana noun with the reading that fits there ([#690](https://github.com/sokcuri/hdTrans/issues/690)) ([74cfbc8](https://github.com/sokcuri/hdTrans/commit/74cfbc8c8884e56c40f4d304fc31af149068e86e))
* **segment:** give a verb's one-kanji ending to the noun it starts ([#688](https://github.com/sokcuri/hdTrans/issues/688)) ([a14366f](https://github.com/sokcuri/hdTrans/commit/a14366fcee0ef0bdc27f38597a24c175c5e170b0))
* **segment:** let a phrase X の Y yield to a longer noun that starts at Y ([#687](https://github.com/sokcuri/hdTrans/issues/687)) ([4f40187](https://github.com/sokcuri/hdTrans/commit/4f40187c47c3965aab61b14d8c2e586670b1dbcd))
* **segment:** take a longer reading that ends at a word when the retries run out ([#693](https://github.com/sokcuri/hdTrans/issues/693)) ([2d3cb75](https://github.com/sokcuri/hdTrans/commit/2d3cb75aa13f095b85bec53577a8876559eaa1a7))
* **voice:** read causatives of feelings as -게 하다, causative せ before ねえ as the negative, and 僕に聞かれても as 나한테 물어도 ([#670](https://github.com/sokcuri/hdTrans/issues/670)) ([89b94e3](https://github.com/sokcuri/hdTrans/commit/89b94e3ae37a85e7ecb7e425230952e3e22791a3))

## [0.9.2](https://github.com/sokcuri/hdTrans/compare/v0.9.1...v0.9.2) (2026-11-06)


### Bug Fixes

* **dict:** count 一体 right after a creature or machine before a particle, read 前に before stepping out as 앞으로, and クラス after a post as 급 ([#638](https://github.com/sokcuri/hdTrans/issues/638)) ([9fe71c6](https://github.com/sokcuri/hdTrans/commit/9fe71c66f4ed5fa9ebf1e55742c06c77d7021bb8))
* **dict:** keep a line-opening イヤ、 as 아니 when the line has a single comma ([#674](https://github.com/sokcuri/hdTrans/issues/674)) ([66d1267](https://github.com/sokcuri/hdTrans/commit/66d1267895e6f60b516cc32e13876f32fd896062))
* **dict:** read comparative ずっと as 훨씬, とても before 無理 or 思えない as 도저히, line-opening イヤ、 as 아니 and どうした before the listener as 무슨 일이야 ([#644](https://github.com/sokcuri/hdTrans/issues/644)) ([082d50c](https://github.com/sokcuri/hdTrans/commit/082d50c197bb98a75542cb3c6ee7ddfc84c1a088))
* **dict:** read fiction's kanji words and sound words by their sense, and 一振り after a seasoning as 한 번 뿌림 ([#636](https://github.com/sokcuri/hdTrans/issues/636)) ([5e06e39](https://github.com/sokcuri/hdTrans/commit/5e06e3961f92e7a7d64a9cce4681c440773f0431))
* **dict:** read katakana slang by its meaning and Kansai clause ends in their standard forms ([#641](https://github.com/sokcuri/hdTrans/issues/641)) ([dcd4602](https://github.com/sokcuri/hdTrans/commit/dcd46026f1bbbacb025904d7fecf5d41e0cfa722))
* **dict:** read rare and variant kanji, the old attributive き, stem suffixes and そんな訳無い by their standard words ([#657](https://github.com/sokcuri/hdTrans/issues/657)) ([dda210a](https://github.com/sokcuri/hdTrans/commit/dda210aff274e14ffd441dd192c7362d68007dba))
* **dict:** read ソウル in a katakana compound as 소울, 神主 as 신관 and 鍛冶屋さん as 대장장이 ([#656](https://github.com/sokcuri/hdTrans/issues/656)) ([2ef1a2b](https://github.com/sokcuri/hdTrans/commit/2ef1a2b9d8e761cf09d4db0a921a7b6be2cfe263))
* **dict:** read になるほど, a verbal noun's せい, 様 after a bracket and でもって as the chunks they are ([#643](https://github.com/sokcuri/hdTrans/issues/643)) ([d43c484](https://github.com/sokcuri/hdTrans/commit/d43c48418ad7325214e117d752f8c8dcadc99225))
* **dict:** read 大変 as 힘들다, 큰일 or the alarm 큰일이다, and set phrases of captions (には及びません, お帰りください, 相談ものる) ([#662](https://github.com/sokcuri/hdTrans/issues/662)) ([b07d4a1](https://github.com/sokcuri/hdTrans/commit/b07d4a149881b6475f52a51ae85e745a5082ebbf))
* **dict:** read 流す of a film as 틀다 and of a remark as 넘기다, and 取れる of gear or a crop as 벗겨지다 or 나다 ([#646](https://github.com/sokcuri/hdTrans/issues/646)) ([4dae238](https://github.com/sokcuri/hdTrans/commit/4dae23873b329e220e9145da5fccdf8830f22404))
* **dict:** translate one-sense words that stayed as sounds, katakana ハズ as はず and くだせぇ as ください ([#642](https://github.com/sokcuri/hdTrans/issues/642)) ([deec68f](https://github.com/sokcuri/hdTrans/commit/deec68f0c8be11f6a16e31ebadbc69e371ad864e))
* **grammar:** end a し before a full stop inside a quote as -거든, as before 」 ([#663](https://github.com/sokcuri/hdTrans/issues/663)) ([e9f2f90](https://github.com/sokcuri/hdTrans/commit/e9f2f902555f9f776105d278651605b5f515c063))
* **grammar:** end a し before a full stop inside a quote only after a verb ([#675](https://github.com/sokcuri/hdTrans/issues/675)) ([142c61b](https://github.com/sokcuri/hdTrans/commit/142c61bf1ecf52927e6ac7dd08ce38009ce93798))
* **grammar:** read a dictionary-form verb + よ at a line end as a warning (-ㄹ 거야, -ㄴ다?) or the speaker's announced move (-ㄹ게) ([#659](https://github.com/sokcuri/hdTrans/issues/659)) ([5a5c1ce](https://github.com/sokcuri/hdTrans/commit/5a5c1ce9eefe192a94cc59a5550b6c55697f74f0))
* **grammar:** read a line-final action verb + から after a word of a promise or a てやる/てあげる as -ㄹ 테니까 ([#664](https://github.com/sokcuri/hdTrans/issues/664)) ([4def152](https://github.com/sokcuri/hdTrans/commit/4def1523c0753896c0c1b50aa0c3a2c21566644b))
* **grammar:** read a verb + と ending a cut-off line as the conditional -면, not the quoting -다고 ([#649](https://github.com/sokcuri/hdTrans/issues/649)) ([7eb3c38](https://github.com/sokcuri/hdTrans/commit/7eb3c38f6f982accf3fcf38df03bcefd4876c64c))
* **grammar:** read the ている of a finished change as the Korean past (ご飯できてるよ 밥 다 됐어) ([#660](https://github.com/sokcuri/hdTrans/issues/660)) ([fe7e3b5](https://github.com/sokcuri/hdTrans/commit/fe7e3b5065d6d72200a2a86b86053d6e4eb84977))
* **grammar:** read つもり asked after ている as 셈: -고 있을 셈이야? with いつまで, else -는 셈이야? ([#665](https://github.com/sokcuri/hdTrans/issues/665)) ([21fa601](https://github.com/sokcuri/hdTrans/commit/21fa60126d675a3414b780dc43c60a693ad2bb58))
* **grammar:** read との between nouns as 와의, 人もの as (이)나 되는, and そう言えば before いい as 그렇게 말하면 ([#652](https://github.com/sokcuri/hdTrans/issues/652)) ([e75bae5](https://github.com/sokcuri/hdTrans/commit/e75bae5b36749d5e55b060e00db605067692f44e))
* **names:** never learn a dictionary word with a particle after it as a document kana name ([#661](https://github.com/sokcuri/hdTrans/issues/661)) ([989f04b](https://github.com/sokcuri/hdTrans/commit/989f04bb9f638dc7ead3bc5101e04a2b6eefd793))
* **names:** read a katakana animal-named person as the name before a saying verb, keep katakana stems before an honorific, and fix three name readings ([#651](https://github.com/sokcuri/hdTrans/issues/651)) ([7f099f9](https://github.com/sokcuri/hdTrans/commit/7f099f93ac53f192a4d23d375a1ff1274d063384))
* **names:** split a spaced ruby reading across its two names, and keep long remarks and words read aloud out of the names ([#666](https://github.com/sokcuri/hdTrans/issues/666)) ([c26b0f9](https://github.com/sokcuri/hdTrans/commit/c26b0f932391db7bd59c320eed754e389801322e))
* **release:** read sentence endings, document names and Chinese notes by their use ([db18dc8](https://github.com/sokcuri/hdTrans/commit/db18dc812c072e087349194dd201808b72bf96b9))
* **sound:** read a stutter written without a separator, a verb's katakana ッ, and ソコ and ニオイ as the words they are ([#635](https://github.com/sokcuri/hdTrans/issues/635)) ([af1f76b](https://github.com/sokcuri/hdTrans/commit/af1f76b4ff4cc209d5c4fdb19ee31644ff15f161))
* **spoken:** read ちゃった before らしい as てしまった, and an ichidan られ before しまう as the passive ([#647](https://github.com/sokcuri/hdTrans/issues/647)) ([06a8aed](https://github.com/sokcuri/hdTrans/commit/06a8aed6cfbc07511163905581fe5fbb7ebf1cfc))
* **text:** keep Chinese notes written in traditional characters as written ([#654](https://github.com/sokcuri/hdTrans/issues/654)) ([5bbe78a](https://github.com/sokcuri/hdTrans/commit/5bbe78a26ec54afb2e1d644954de97b4317a7ffb))
* **text:** read Japanese words that hold a Chinese word as Japanese, and keep -ㄹ게 to the speaker's own move ([#678](https://github.com/sokcuri/hdTrans/issues/678)) ([93bfc52](https://github.com/sokcuri/hdTrans/commit/93bfc5251d3ab09c3b5546cc1a1bd6fb553beb54))
* **voice:** keep the (ら)れ after 誰かに or 何者かに passive, not respectful ([#677](https://github.com/sokcuri/hdTrans/issues/677)) ([eb27c7c](https://github.com/sokcuri/hdTrans/commit/eb27c7c9d0091bd8b22330b475e31971c1177e38))
* **voice:** read the (ら)れ of intransitive and お・ご verbs with no agent, なされ and an honoured sayer's と/そう言われた as respectful ([#653](https://github.com/sokcuri/hdTrans/issues/653)) ([9c42ae5](https://github.com/sokcuri/hdTrans/commit/9c42ae58415f02219f6f9ad8536e45e079d829f7))

## [0.9.1](https://github.com/sokcuri/hdTrans/compare/v0.9.0...v0.9.1) (2026-11-05)


### Bug Fixes

* **analysis:** read an ichidan continuative between an object and its next clause, and a stem before さえすれば, as the verb ([#631](https://github.com/sokcuri/hdTrans/issues/631)) ([13d0fa8](https://github.com/sokcuri/hdTrans/commit/13d0fa8354e5e33b22624c6797776833e8d4b764))
* **build:** build with GCC 15 ([#632](https://github.com/sokcuri/hdTrans/issues/632)) ([8083e3a](https://github.com/sokcuri/hdTrans/commit/8083e3a62829edaa3309349397bb76dc4050d56c))
* **dict:** add kana words the dictionary lacked and kana spellings of kanji words ([#620](https://github.com/sokcuri/hdTrans/issues/620)) ([2e94941](https://github.com/sokcuri/hdTrans/commit/2e94941b266a73cb7312265b9fbf7646b1820312))
* **dict:** read clapping 手を打つ as 손뼉을 치다, 言葉を切る as 말을 끊다, and other verb and object pairs in fiction ([#619](https://github.com/sokcuri/hdTrans/issues/619)) ([7c24585](https://github.com/sokcuri/hdTrans/commit/7c245858fce77183601cd413d7cb5e6018cb94af))
* **dict:** read compound verbs and mixed-script words that were split, and drop two wrong word glosses ([#623](https://github.com/sokcuri/hdTrans/issues/623)) ([062f4a3](https://github.com/sokcuri/hdTrans/commit/062f4a32eb240e7f1ef3c7d9ea5b68b1da6a0905))
* **dict:** read ordinal 目にして, な程度 and なる程度, 一振り and 一 before a person as the words they are, not split ([#634](https://github.com/sokcuri/hdTrans/issues/634)) ([ebe24a8](https://github.com/sokcuri/hdTrans/commit/ebe24a82ec942c82e1a917b64703b3b3dab9c4d5))
* **dict:** read set phrases the dictionary lacked, and なんだ after an interjection as 뭐야 ([#625](https://github.com/sokcuri/hdTrans/issues/625)) ([43e307e](https://github.com/sokcuri/hdTrans/commit/43e307e669b5b508b00a41d1c8cfb09f90a8cca5))
* **dict:** read the word before なんだろう after って, kana おんなじ and うるせ, and ご機嫌を取る instead of dropping them ([#610](https://github.com/sokcuri/hdTrans/issues/610)) ([d710681](https://github.com/sokcuri/hdTrans/commit/d710681dc72d757391e97c4d45edf09e73fd6753))
* **dict:** read 一人 of being alone as 혼자 before じゃない, after いつも or a pronoun subject, before 寂しい and 時, and 一人頭 as 1인당 ([#598](https://github.com/sokcuri/hdTrans/issues/598)) ([bd13e4b](https://github.com/sokcuri/hdTrans/commit/bd13e4bfd3cfd96b95d8f988584678b6d016c3a8))
* **dict:** read 今度 before a plan as 다음에, 並ぶ as 줄을 서다 or 나란히 서다, and 支える a stumbling person as 부축하다 ([#594](https://github.com/sokcuri/hdTrans/issues/594)) ([6e0e793](https://github.com/sokcuri/hdTrans/commit/6e0e79330788e3844cec34b5ba6d8a693de5bd78))
* **dict:** read 最後は before a clause of how it ended as 마지막에는, and 扱う with a manner as 다루다 ([#596](https://github.com/sokcuri/hdTrans/issues/596)) ([e6813e6](https://github.com/sokcuri/hdTrans/commit/e6813e60bc3ef46b6548a59591df97386d22efb8))
* **dict:** read 収まる of a feeling as 가라앉다, 引かない with no object as 물러서지 않다, and 仕込む of a device as 넣다 ([#630](https://github.com/sokcuri/hdTrans/issues/630)) ([7233c8f](https://github.com/sokcuri/hdTrans/commit/7233c8f2e9f0e301294d3795718f060dd604ff2a))
* **dict:** read 弾く as 튕기다 only on a clear cue and keep an unknown object 연주하다 ([#628](https://github.com/sokcuri/hdTrans/issues/628)) ([b391e0e](https://github.com/sokcuri/hdTrans/commit/b391e0e3cc6f779fa45e034706386c6c5df517f2))
* **dict:** read 手 of a trick as 수, 手当を！ as 치료, と目があった as 시선이 마주치다, a line-initial 手前 as 네놈, and 痛い目を見る as 따끔한 맛을 보다 ([#601](https://github.com/sokcuri/hdTrans/issues/601)) ([684e861](https://github.com/sokcuri/hdTrans/commit/684e86130e0b675607345078e8472f391d64ed2c))
* **dict:** read 拝める as 볼 수 있다 and ついている beside someone as 붙어 있다 ([#633](https://github.com/sokcuri/hdTrans/issues/633)) ([9760ece](https://github.com/sokcuri/hdTrans/commit/9760ecea71fe347763197e75e38b6de7ddfb0b2b))
* **dict:** read 散っていく of people as 흩어지다 and 聞いてきた with no object as 물어 오다 ([#629](https://github.com/sokcuri/hdTrans/issues/629)) ([0f1d4d7](https://github.com/sokcuri/hdTrans/commit/0f1d4d77e8ebf7806243a6e048d31c55c925858d))
* **dict:** read 柄, 始末, 元, 舐める, 弾く and 利く by the words around them in fiction ([#624](https://github.com/sokcuri/hdTrans/issues/624)) ([935f0fa](https://github.com/sokcuri/hdTrans/commit/935f0fa90546a0f2b3271f118c86e61ae5abbaf7))
* **dict:** read 治める as 다스리다, 承りました and くそが as answers and curses, Xいわく as 왈, and other fiction words ([#616](https://github.com/sokcuri/hdTrans/issues/616)) ([6e207bc](https://github.com/sokcuri/hdTrans/commit/6e207bc3af2eac671a591b079464bd6d94b7c8ce))
* **dict:** read 訳 before 分かる as 영문, as a reason after その or at a start as 이유, 訳無い and 訳がない as -을 리가 없다 ([#595](https://github.com/sokcuri/hdTrans/issues/595)) ([d89c447](https://github.com/sokcuri/hdTrans/commit/d89c4473e37297863de6d890863d67ec8f95e4bb))
* **grammar:** end the clause at a space after a verb's な, read ちゃお and ていこ as volitionals, and observe 気になる, 始まる and ツイてる with な ([#614](https://github.com/sokcuri/hdTrans/issues/614)) ([9fffc8a](https://github.com/sokcuri/hdTrans/commit/9fffc8aceb9b4945209da843c704f9caacfa04a4))
* **grammar:** keep the past before a quoting って, read Aだ Bだって as a listing, and 面倒見る as a verb ([#599](https://github.com/sokcuri/hdTrans/issues/599)) ([fcc17de](https://github.com/sokcuri/hdTrans/commit/fcc17deddd273e48c4e198e7dffbf8789684f844))
* **grammar:** read a godan imperative before a closing っ as -아/어라, not the potential stem ([#611](https://github.com/sokcuri/hdTrans/issues/611)) ([212e45c](https://github.com/sokcuri/hdTrans/commit/212e45ca2707f9708d5173cc862c1bf9479623b7))
* **grammar:** read a noun's だって before a predicate as 도, keeping (이)라도 for an indefinite, a condition or the least able, and quote it before a verb of thinking ([#607](https://github.com/sokcuri/hdTrans/issues/607)) ([9c35701](https://github.com/sokcuri/hdTrans/commit/9c357017915b7c676aa77c8032d4f85b4783be7b))
* **grammar:** read a quote said to the speaker in 言われた as -라는 말을 듣다 ([#613](https://github.com/sokcuri/hdTrans/issues/613)) ([b5788c2](https://github.com/sokcuri/hdTrans/commit/b5788c267cf6a1d83622f7c9f9649c251603803f))
* **grammar:** read a quoted んじゃない rebuke as -지 말라고, and an ichidan or させ volitional before a closing な or ね ([#622](https://github.com/sokcuri/hdTrans/issues/622)) ([6423bde](https://github.com/sokcuri/hdTrans/commit/6423bde4d39e862ceaab3eb1342f90a6cd10d048))
* **grammar:** read a sentence-final てもらう or てもらいます as the speaker's demand ([#603](https://github.com/sokcuri/hdTrans/issues/603)) ([ce143d5](https://github.com/sokcuri/hdTrans/commit/ce143d5f05747bd780e646657707edff96637a9c))
* **grammar:** read Xが言うには, a predicate + だと asked back, だからって and ある時 opening a clause, Xなるもの and そういうと by their set meanings ([#626](https://github.com/sokcuri/hdTrans/issues/626)) ([75883be](https://github.com/sokcuri/hdTrans/commit/75883be3c2e44bdd491c2f663a991ccc7fd74566))
* **grammar:** read だって of times and weather, よく … な and いくら … だからって by their meaning ([#639](https://github.com/sokcuri/hdTrans/issues/639)) ([5a95d80](https://github.com/sokcuri/hdTrans/commit/5a95d8017bb44563492b96dcb9be7a3a0760b79b))
* **names:** guess a kanji name in a self-introduction, a call or a speaker label, and drop Sino-read name rows ([#621](https://github.com/sokcuri/hdTrans/issues/621)) ([bfe70fe](https://github.com/sokcuri/hdTrans/commit/bfe70fe627e79383f621c1ec3eb6640755ad28ea))
* **names:** guess a kanji name written once before a person honorific, and fix misread name rows ([#597](https://github.com/sokcuri/hdTrans/issues/597)) ([862922b](https://github.com/sokcuri/hdTrans/commit/862922bfce1aca89f2e9b78107375fb4ec61f794))
* **names:** read a single kanji with a person row as the name when it says something or labels a line ([#618](https://github.com/sokcuri/hdTrans/issues/618)) ([345fb15](https://github.com/sokcuri/hdTrans/commit/345fb153114600c12845c8874a918ea0dd06bd97))
* **normalize:** keep the lookups of each RewriteSlurred call to its own thread ([#648](https://github.com/sokcuri/hdTrans/issues/648)) ([d16e08e](https://github.com/sokcuri/hdTrans/commit/d16e08ee384a87ac43ded94d6089e531086f571d))
* **release:** read casual negatives, だって, voice and fiction senses by their meaning ([b3522e3](https://github.com/sokcuri/hdTrans/commit/b3522e3326418d632a6c42de298b2fe11cd12bcd))
* **sense:** read 並んで before a posture or walking verb as the adverb 나란히 alone ([#637](https://github.com/sokcuri/hdTrans/issues/637)) ([fbfdde2](https://github.com/sokcuri/hdTrans/commit/fbfdde205276b3944138f516bd7012263a010ad1))
* **spoken:** keep お疲れねえ and a drawn call ねえよう as ねえ, and read こんなの訳無い as 쉽다 ([#640](https://github.com/sokcuri/hdTrans/issues/640)) ([28a8920](https://github.com/sokcuri/hdTrans/commit/28a8920d549c990bf54cda2d05f979847ee65816))
* **spoken:** read slurred spellings and a contracted する or る verb as the standard forms ([#617](https://github.com/sokcuri/hdTrans/issues/617)) ([099cc9b](https://github.com/sokcuri/hdTrans/commit/099cc9b7639ea43472bec385676bb7e70776da1b))
* **spoken:** read ねえ after an ichidan stem at a line end, after た こと, らしく and わけが, and a line-initial ねえよ as negatives ([#606](https://github.com/sokcuri/hdTrans/issues/606)) ([68e85b0](https://github.com/sokcuri/hdTrans/commit/68e85b0ab3731cffac55ff6527322793c9bbbfcb))
* **voice:** read a dictionary られ word with an object as the potential ([#609](https://github.com/sokcuri/hdTrans/issues/609)) ([6aac82e](https://github.com/sokcuri/hdTrans/commit/6aac82e89508e12f84d14ebc392783fa922ca202))
* **voice:** read 言われた after an honoured sayer's bracketed quote as 하시다, side words as words, and られる before an honoured person as respectful ([#645](https://github.com/sokcuri/hdTrans/issues/645)) ([b9b67bf](https://github.com/sokcuri/hdTrans/commit/b9b67bf6271d28d2254297ab611a2ca4f833b1a4))

## [0.9.0](https://github.com/sokcuri/hdTrans/compare/v0.8.4...v0.9.0) (2026-11-05)

### 라이선스 변경

라이선스를 MPL-2.0에서 AGPL-3.0-only로 바꿨습니다. 자세한 내용은 README의 라이선스 절을 참고하세요.


### Features

* **grammar:** end a quoted reason in し with -거든, -거든요 or -잖아, not -고 ([#511](https://github.com/sokcuri/hdTrans/issues/511)) ([9ef7763](https://github.com/sokcuri/hdTrans/commit/9ef77639d35fd78041582e05c339619fa4ec334d))
* **grammar:** read と before the same person's next act as -고는 ([#500](https://github.com/sokcuri/hdTrans/issues/500)) ([34a35c1](https://github.com/sokcuri/hdTrans/commit/34a35c14386044306cb5c42b6404f57207c8a3cd))
* **names:** learn unknown kana names and family names across a document ([#554](https://github.com/sokcuri/hdTrans/issues/554)) ([10bd1b4](https://github.com/sokcuri/hdTrans/commit/10bd1b4951c34ec43a85ccb2ce5cc220037400ef))
* **release:** cut critical mistranslations, learn names across a document and move to AGPL-3.0-only ([b92e49a](https://github.com/sokcuri/hdTrans/commit/b92e49ace4af9a8c1e5012f8b7598d22526c1330))
* 라이선스를 AGPL-3.0-only로 변경 ([#589](https://github.com/sokcuri/hdTrans/issues/589)) ([be52ec0](https://github.com/sokcuri/hdTrans/commit/be52ec04db1a841aee611f1454291ec0eac9b67f))


### Bug Fixes

* **compose:** keep a typed space before a noun after it ([#543](https://github.com/sokcuri/hdTrans/issues/543)) ([b372d2f](https://github.com/sokcuri/hdTrans/commit/b372d2f7f2f8a9a062af56a3c59b5f6dab6cf676))
* **dict:** add a second batch of frequent unknown words from the pools ([#556](https://github.com/sokcuri/hdTrans/issues/556)) ([89661ba](https://github.com/sokcuri/hdTrans/commit/89661ba40da2766600c27caab3567d38791b25cc))
* **dict:** add a second batch of kanji words of fiction read one character at a time ([#577](https://github.com/sokcuri/hdTrans/issues/577)) ([4ed6eaa](https://github.com/sokcuri/hdTrans/commit/4ed6eaa14121afb6bc9212ce17c9c7bc5e94db90))
* **dict:** add frequent unknown words from the subtitle, voice and old-novel pools ([#550](https://github.com/sokcuri/hdTrans/issues/550)) ([58909e4](https://github.com/sokcuri/hdTrans/commit/58909e46c546032de7c60ae109c87d3ee3fd3ead))
* **dict:** add kana spellings from ruby readings of the pools and read them before で ([#567](https://github.com/sokcuri/hdTrans/issues/567)) ([7f5b576](https://github.com/sokcuri/hdTrans/commit/7f5b576d4339360ef2665d2259243fd3a336d929))
* **dict:** add kanji words of fiction that were read one character at a time ([#573](https://github.com/sokcuri/hdTrans/issues/573)) ([54202d1](https://github.com/sokcuri/hdTrans/commit/54202d1cb6b0b2f20f8d86aea140989230c15593))
* **dict:** add missing words, idioms and colloquial forms ([#518](https://github.com/sokcuri/hdTrans/issues/518)) ([ecc7b4f](https://github.com/sokcuri/hdTrans/commit/ecc7b4f8d1c92248d87504c753d44aaf11fe6bba))
* **dict:** add senses with a clean cue and the missing senses of polysemous words ([#521](https://github.com/sokcuri/hdTrans/issues/521)) ([a6dfbbf](https://github.com/sokcuri/hdTrans/commit/a6dfbbfc0f05b27e1fa304853c6903e05f2a16f3))
* **dict:** choose 付き合う, 送る, 手を打つ, いただく, 言いつける and ゆるさない by their context ([#522](https://github.com/sokcuri/hdTrans/issues/522)) ([7d1ba4d](https://github.com/sokcuri/hdTrans/commit/7d1ba4d72b59bf6e244ce903b0ebfa417db3d0c9))
* **dict:** correct wrong glosses and defaults, names rows over common words, and colloquial contractions ([#520](https://github.com/sokcuri/hdTrans/issues/520)) ([2ffd252](https://github.com/sokcuri/hdTrans/commit/2ffd252adc52bf97e3778033548f448d9a1aa360))
* **dict:** drop or fence fused rows that won across the real word boundary ([#540](https://github.com/sokcuri/hdTrans/issues/540)) ([46997f8](https://github.com/sokcuri/hdTrans/commit/46997f8e9b0b73ed8dcf2ed49c49e7f99470c430))
* **dict:** fence more fused rows: まあな, いやな, まずいな, とかで+き, んでしょうか, person にしてもらう ([#542](https://github.com/sokcuri/hdTrans/issues/542)) ([e4f101e](https://github.com/sokcuri/hdTrans/commit/e4f101edb518dcb1cde2da3679dfa1c7972f80a4))
* **dict:** pick the common sense of 一人, 頃, 命, しっかり, もう and 気持ち from the words around them ([#551](https://github.com/sokcuri/hdTrans/issues/551)) ([90454d5](https://github.com/sokcuri/hdTrans/commit/90454d5be292ae63dd5488bd21b951e9ec247eed))
* **dict:** read katakana スキ as 좋아, 仰ぐ as 우러러보다, この手の中 as 이 손 안, and 目下, 本当なら, 全く by their cues ([#592](https://github.com/sokcuri/hdTrans/issues/592)) ([9a9eba7](https://github.com/sokcuri/hdTrans/commit/9a9eba781d3bd1261e258adc0c93bb5fb0c37625))
* **dict:** read negated 感心しない, 心中する and 炎上 by their sense ([#526](https://github.com/sokcuri/hdTrans/issues/526)) ([6013320](https://github.com/sokcuri/hdTrans/commit/60133206adcbffc6aeb620e6eebca9bb2ea70420))
* **dict:** read notice and narration words by their neighbours ([#498](https://github.com/sokcuri/hdTrans/issues/498)) ([046e49d](https://github.com/sokcuri/hdTrans/commit/046e49d7b80a6a27f3b10b3f438c3fbc1c63789d))
* **dict:** read うまい past degree adverbs and a topic comma by its subject ([#510](https://github.com/sokcuri/hdTrans/issues/510)) ([6a1561d](https://github.com/sokcuri/hdTrans/commit/6a1561dcd5acc95a1e9308c52db6cfc6218ac75f))
* **dict:** read かける, 取る, 持つ and よく by their object, 本当だね as 정말, and sentence-final もん as 걸 ([#558](https://github.com/sokcuri/hdTrans/issues/558)) ([b52d167](https://github.com/sokcuri/hdTrans/commit/b52d167e331572a87fcc2b74fc3b0a43dcf8f51f))
* **dict:** read それは違う, も付き合う, 止める, 最後の方, 叩く and 覚える by their common sense ([#553](https://github.com/sokcuri/hdTrans/issues/553)) ([f8d5a24](https://github.com/sokcuri/hdTrans/commit/f8d5a24aaafb8dff4517cf8a943768a3448c08fa))
* **dict:** read そんな気する as 생각이 들다, あと before a number or after a list, and a negated 気付く as 알아차리지 못하다 ([#571](https://github.com/sokcuri/hdTrans/issues/571)) ([ab7daf2](https://github.com/sokcuri/hdTrans/commit/ab7daf2fa61496a382657953a91156dd30d9cc6c))
* **dict:** read って事 after a past copula as -었다는, and drop middle dots from new spec text ([#583](https://github.com/sokcuri/hdTrans/issues/583)) ([6dc8380](https://github.com/sokcuri/hdTrans/commit/6dc838098568976f5151c73cbb8bfed8b3b508ff))
* **dict:** read って事 as (이)라는 것, 何のこと as 무슨 말, a closing ちょっと…… as 잠깐 and いっぱい before a verb as 많이 ([#566](https://github.com/sokcuri/hdTrans/issues/566)) ([8d6a300](https://github.com/sokcuri/hdTrans/commit/8d6a3005bf01fa6ffdf3de50fedb7e34e964b678))
* **dict:** read まったく before a negative as 전혀, a door that 開く as 열리다, の中で a place as 안에서, and 近づこう as 다가가다 ([#580](https://github.com/sokcuri/hdTrans/issues/580)) ([297664f](https://github.com/sokcuri/hdTrans/commit/297664fcf03e43196222ab9971111293fc638b69))
* **dict:** read 元 before a noun as 전, 元は and 元いた as 원래, が元で as 원인, and 元に戻す as 원래대로 ([#591](https://github.com/sokcuri/hdTrans/issues/591)) ([7e4023f](https://github.com/sokcuri/hdTrans/commit/7e4023f2561e05278fd10f2220811ad33bf3c060))
* **dict:** read 大事 as 중요 or 소중 by the word after it and its subject, and 大分 as 오이타 only with place cues ([#587](https://github.com/sokcuri/hdTrans/issues/587)) ([a6f680c](https://github.com/sokcuri/hdTrans/commit/a6f680c0648b03254ad9f8022bfd95ca7c37494c))
* **dict:** read 様方 as 들, space 中 after a person, and read 零点 as 영점 ([#504](https://github.com/sokcuri/hdTrans/issues/504)) ([318e1cf](https://github.com/sokcuri/hdTrans/commit/318e1cfab0a04981b0c11117803707a84b722b31))
* **dict:** read 特に before 없다 as 특별히 and a person's 所へ as 에게; check rule ids for duplicates ([#560](https://github.com/sokcuri/hdTrans/issues/560)) ([83dd16d](https://github.com/sokcuri/hdTrans/commit/83dd16dc85d39886d0ebe8c75e6f4190a06b0b8d))
* **dict:** read 諸方面 as 여러 방면, a causative before ていただきます as humble, and いつ入れる as 넣다 ([#578](https://github.com/sokcuri/hdTrans/issues/578)) ([4c1d400](https://github.com/sokcuri/hdTrans/commit/4c1d4004a86a3f3665125a5cb8c826629ff27734))
* **dict:** read 転がす as 굴리다, and a ら-less potential after an honoured subject as a potential ([#581](https://github.com/sokcuri/hdTrans/issues/581)) ([1aa561c](https://github.com/sokcuri/hdTrans/commit/1aa561cbbd07ff939464bedfbeda34ff86a855a2))
* **dict:** replace a third batch of Sino-reading and wrong-sense glosses ([#525](https://github.com/sokcuri/hdTrans/issues/525)) ([3af4322](https://github.com/sokcuri/hdTrans/commit/3af432231098e273d22f2c3d7fa65bf1973a44ad))
* **dict:** replace Sino non-word glosses, wrong 보다 markers and numeral name rows; read cut-off military times ([#523](https://github.com/sokcuri/hdTrans/issues/523)) ([32c0a02](https://github.com/sokcuri/hdTrans/commit/32c0a0267c0cd5fc68eba0061392936acfa00332))
* **dict:** replace Sino-reading and wrong-sense glosses with the common meaning ([#524](https://github.com/sokcuri/hdTrans/issues/524)) ([6f1f807](https://github.com/sokcuri/hdTrans/commit/6f1f807c9062377ed75681d34e0265aa7081d3c0))
* **dict:** stop kana spellings of kanji words from taking kana that spell other words ([#532](https://github.com/sokcuri/hdTrans/issues/532)) ([205a54a](https://github.com/sokcuri/hdTrans/commit/205a54afaf1a8931385a6af59bbb3dc52c1af261))
* **grammar:** do not count unknown marks such as ？ as nouns in rules ([#516](https://github.com/sokcuri/hdTrans/issues/516)) ([e26dc5d](https://github.com/sokcuri/hdTrans/commit/e26dc5d57e9c7a9086ea88bc0dd5113d6cee2580))
* **grammar:** end past copula and adjective forms before わ, わね, わよね, ぞ and のね ([#552](https://github.com/sokcuri/hdTrans/issues/552)) ([9481620](https://github.com/sokcuri/hdTrans/commit/9481620723a06b8b0fed489e8ae52e2de546e4a7))
* **grammar:** fix or clear the first meaning-flip suspect rows ([#508](https://github.com/sokcuri/hdTrans/issues/508)) ([370dd9b](https://github.com/sokcuri/hdTrans/commit/370dd9b30a19efe94fa702516b75fda5c7795893))
* **grammar:** fix or clear the next meaning-flip suspect rows ([#512](https://github.com/sokcuri/hdTrans/issues/512)) ([f6f83dc](https://github.com/sokcuri/hdTrans/commit/f6f83dc33fee17b0ca9576cf444f108fbe90e3f5))
* **grammar:** keep the meaning of ないと, 言ってるでしょ, ながら+な, じゃなくて and の before abstract nouns ([#495](https://github.com/sokcuri/hdTrans/issues/495)) ([58b3aa6](https://github.com/sokcuri/hdTrans/commit/58b3aa66171b8775a5dac8a64c63b72a6aa7132c))
* **grammar:** keep the voice of fixed passive and benefactive forms; kana-stem ん negatives; で after a medium ([#528](https://github.com/sokcuri/hdTrans/issues/528)) ([379e077](https://github.com/sokcuri/hdTrans/commit/379e07799fc0184dd860d01ca26f7a309b848cd6))
* **grammar:** keep 元気か before どうか or a verb as a question about health, not the greeting 잘 지내 ([#604](https://github.com/sokcuri/hdTrans/issues/604)) ([c970c98](https://github.com/sokcuri/hdTrans/commit/c970c98a11d86674ee070194ecd060f2781b974e))
* **grammar:** let a person who looks go on with -고는, and read only name-like お nouns as persons ([#509](https://github.com/sokcuri/hdTrans/issues/509)) ([e5ac833](https://github.com/sokcuri/hdTrans/commit/e5ac833a33ef543cb6989678ff9051c6eec7d327))
* **grammar:** narrow local rules that read the wrong word in crit lines ([#527](https://github.com/sokcuri/hdTrans/issues/527)) ([94a0f73](https://github.com/sokcuri/hdTrans/commit/94a0f738f0649ffa9f571f2d0fe730eec53d51bf))
* **grammar:** read a final ってば as -다니까/-라니까, and after a closing noun as -도 참 ([#562](https://github.com/sokcuri/hdTrans/issues/562)) ([c813fb2](https://github.com/sokcuri/hdTrans/commit/c813fb2820bad8e13b096fa7daced255645daf31))
* **grammar:** read a kana pronoun before a spaced だって as 도, take only a verb as the quoting verb after たって, and keep 胸高鳴る ([#602](https://github.com/sokcuri/hdTrans/issues/602)) ([eef3c66](https://github.com/sokcuri/hdTrans/commit/eef3c66fe5e5e676677c9a4ea630fa37f6ac1b6a))
* **grammar:** read a notice 方 as 분 and のため by its noun ([#494](https://github.com/sokcuri/hdTrans/issues/494)) ([e6f8bc4](https://github.com/sokcuri/hdTrans/commit/e6f8bc4653df3c08056970ba02f3dd65368fcbea))
* **grammar:** read a song topic's 配信開始, a questioning とでも思う, and the speaker's 困っている ([#514](https://github.com/sokcuri/hdTrans/issues/514)) ([b00f55c](https://github.com/sokcuri/hdTrans/commit/b00f55c0e4cdb0efd30928ef5bf6f26cfe5f3a44))
* **grammar:** read agents, sayings, gradual changes and 同時に after と; read 少しすると as 잠시 후 ([#506](https://github.com/sokcuri/hdTrans/issues/506)) ([83869ec](https://github.com/sokcuri/hdTrans/commit/83869ec7385ea64db952f6aed778ab44ad8118b0))
* **grammar:** read genteel ませんこと, rhetorical あるまい, reported だとよ and old かもしれぬ endings ([#546](https://github.com/sokcuri/hdTrans/issues/546)) ([0069dc5](https://github.com/sokcuri/hdTrans/commit/0069dc5d261fe2ab12b938bed981f249a22a22f2))
* **grammar:** read invitations after a place, そう言ってるでしょ, じゃなくて before a feeling and a kept ていないと ([#499](https://github.com/sokcuri/hdTrans/issues/499)) ([95bedc5](https://github.com/sokcuri/hdTrans/commit/95bedc55dfe4c634b4f73368c88ec4c31b1fc33c))
* **grammar:** read polite states, reached degrees, good results and manners of speaking after と ([#502](https://github.com/sokcuri/hdTrans/issues/502)) ([9d69e97](https://github.com/sokcuri/hdTrans/commit/9d69e979eb5491af5de72fa51cfb860bb03bda1a))
* **grammar:** read quoted たって, concessive ろうと, ませんと, てみせます and offered るよ by their use ([#536](https://github.com/sokcuri/hdTrans/issues/536)) ([11257ad](https://github.com/sokcuri/hdTrans/commit/11257ad2e86d6e1eb05445f21b6cd457ebdaa1d3))
* **grammar:** read the ん negative before だろう and じゃろう as ない ([#515](https://github.com/sokcuri/hdTrans/issues/515)) ([4bdbf46](https://github.com/sokcuri/hdTrans/commit/4bdbf4670325f9eeb3d5b15fd2b4ad21b953bac2))
* **grammar:** read who likes, who can and suffix nouns by their role ([#529](https://github.com/sokcuri/hdTrans/issues/529)) ([688018d](https://github.com/sokcuri/hdTrans/commit/688018d3103758343f0ba41193588e9b0933d926))
* **grammar:** read ㄹ stems before a finding as -니, ている before what breaks in as -는데, and past in だ ([#505](https://github.com/sokcuri/hdTrans/issues/505)) ([55b4b4b](https://github.com/sokcuri/hdTrans/commit/55b4b4b5d036c2e4b97505c90fd114e51bceb21d))
* **grammar:** read ㄹ stems before a finding as -니, ている before what breaks in as -는데, and past in だ ([#505](https://github.com/sokcuri/hdTrans/issues/505)) ([962fb34](https://github.com/sokcuri/hdTrans/commit/962fb3462813ff5ac3409daa7d3b7bfcd2984418))
* **grammar:** read ちゃう/ちまう before かも and いい, and ちまう after i-row stems ([#555](https://github.com/sokcuri/hdTrans/issues/555)) ([7aa75e8](https://github.com/sokcuri/hdTrans/commit/7aa75e87cc6f88c846ae399a48c093e48b2a2f45))
* **grammar:** read でしたっけ after appearance そう and adjectival nouns, and ちゃう before わね, わよね, んだもん ([#575](https://github.com/sokcuri/hdTrans/issues/575)) ([0c77ca3](https://github.com/sokcuri/hdTrans/commit/0c77ca3ae21d61268fd99b73875da95d24af8a0f))
* **grammar:** read と after an act as -자, keep -니 before what was found ([#493](https://github.com/sokcuri/hdTrans/issues/493)) ([913587d](https://github.com/sokcuri/hdTrans/commit/913587d3938101d6ce370ace62630f7a1fa797b4))
* **grammar:** read なんか無い, ても…やること, について before talk and Nでは厳しい by their sense ([#534](https://github.com/sokcuri/hdTrans/issues/534)) ([709c792](https://github.com/sokcuri/hdTrans/commit/709c792deef5163a20043462014f43031618c18b))
* **grammar:** read のために after a cause and 何のため、 by their sense ([#503](https://github.com/sokcuri/hdTrans/issues/503)) ([4e720ad](https://github.com/sokcuri/hdTrans/commit/4e720ad146fda2027b96c5288d32c4dd6eb75124))
* **grammar:** read のではありませぬか as 아니옵니까, 四人前 as 4인분, and an object を後ろ盾に出来れば as (으)로 할 수 있으면 ([#586](https://github.com/sokcuri/hdTrans/issues/586)) ([8efd10b](https://github.com/sokcuri/hdTrans/commit/8efd10bf44f2edfa30cf7d6a72b12aa8c7f5b2ef))
* **grammar:** read もんね after polite forms, もんな and drawn もんなー as 잖아 ([#565](https://github.com/sokcuri/hdTrans/issues/565)) ([729d969](https://github.com/sokcuri/hdTrans/commit/729d9695c2e5909eddf7bdffbdc09889046d7a30))
* **grammar:** read 元気 asked as a greeting or wished at parting as 잘 지내다, and kana 元気だせ as 힘내 ([#593](https://github.com/sokcuri/hdTrans/issues/593)) ([3202f73](https://github.com/sokcuri/hdTrans/commit/3202f73274f7f1b644a08cbd389dad3dda26acd7))
* **katakana:** read native words spelled in katakana for emphasis ([#537](https://github.com/sokcuri/hdTrans/issues/537)) ([dd958ce](https://github.com/sokcuri/hdTrans/commit/dd958ce6609a6165fb71d8e4404004641288b488))
* **katakana:** read whole i-adjectives, っと adverbs and polite endings spelled in katakana ([#548](https://github.com/sokcuri/hdTrans/issues/548)) ([cbd38b1](https://github.com/sokcuri/hdTrans/commit/cbd38b174903f00a2af7bbf0b6af2a87bd9f0288))
* **kin:** choose 오빠/형 and 언니/누나 by a clear sign of the speaker's sex, and read a bare お兄 as 오빠 ([#576](https://github.com/sokcuri/hdTrans/issues/576)) ([52630ff](https://github.com/sokcuri/hdTrans/commit/52630ffd9749ce51b66a04cd5fd46a9fdfa62c0b))
* **names:** drop a second batch of name-layer rows that override common words or write a gloss as a name ([#588](https://github.com/sokcuri/hdTrans/issues/588)) ([679170f](https://github.com/sokcuri/hdTrans/commit/679170f9e6d0d13bb7e3969d2c610535075836cf))
* **names:** drop name-layer rows that override common words or write a gloss as a name ([#582](https://github.com/sokcuri/hdTrans/issues/582)) ([9d85d95](https://github.com/sokcuri/hdTrans/commit/9d85d95249926bd4e33b07026a73ab2ea922b5a2))
* **names:** learn a hiragana name that is also a verb form when the document puts it before は, を or へ ([#570](https://github.com/sokcuri/hdTrans/issues/570)) ([cb00ef5](https://github.com/sokcuri/hdTrans/commit/cb00ef53323b3d77889218132a3e7cc80aa0e002))
* **names:** learn repeated hiragana names whose halves are words, and read unplaced kana after nouns and doubled sounds ([#564](https://github.com/sokcuri/hdTrans/issues/564)) ([ef83dd7](https://github.com/sokcuri/hdTrans/commit/ef83dd7ea31dce0a5340430cb205e89b5fdb870d))
* **names:** read a kanji name row as the person before a verb of saying after は or も, and full names with one- or three-kanji parts ([#579](https://github.com/sokcuri/hdTrans/issues/579)) ([c9e271d](https://github.com/sokcuri/hdTrans/commit/c9e271d112a615e729d42a35c4418fd408d2d4c5))
* **names:** read a word with a person's name row as the name before a predicate of a person ([#519](https://github.com/sokcuri/hdTrans/issues/519)) ([ae8a2fd](https://github.com/sokcuri/hdTrans/commit/ae8a2fdae7ac1dbf9ee327da6c65b2867b2a93f8))
* **names:** read kanji names no dictionary has by name readings of their kanji, and drawn one-kanji nicknames ([#568](https://github.com/sokcuri/hdTrans/issues/568)) ([bcca2c8](https://github.com/sokcuri/hdTrans/commit/bcca2c87afab4a31f640ad94ef507ccbd947b281))
* **names:** read the surname and given name of a full name the document writes as that person alone ([#574](https://github.com/sokcuri/hdTrans/issues/574)) ([8122237](https://github.com/sokcuri/hdTrans/commit/8122237b35adf33c739c74c66c4cf6927d391626))
* **names:** read 成 before an honorific as the name and drop hanja-gloss name rows ([#538](https://github.com/sokcuri/hdTrans/issues/538)) ([b5d36ac](https://github.com/sokcuri/hdTrans/commit/b5d36ac0adc2052baca364e04645e4fe3a389194))
* **names:** write hiragana names and nicknames as names, not kana words ([#531](https://github.com/sokcuri/hdTrans/issues/531)) ([9f10665](https://github.com/sokcuri/hdTrans/commit/9f106654d1b87776b2180ff1448cff95fa30c218))
* **normalize:** read a doubled 々 after two kanji as the word said again ([#584](https://github.com/sokcuri/hdTrans/issues/584)) ([cb4a92d](https://github.com/sokcuri/hdTrans/commit/cb4a92d4285c22003b7f7b233dbebedafb360923))
* **rules:** read なんで after a parting space as 왜 ([#545](https://github.com/sokcuri/hdTrans/issues/545)) ([d115e7d](https://github.com/sokcuri/hdTrans/commit/d115e7ddd8e031b3129ab45e253b5e6d34d73efd))
* **segment:** a particle reading that runs into the next word yields to the particle ([#544](https://github.com/sokcuri/hdTrans/issues/544)) ([eff6bd5](https://github.com/sokcuri/hdTrans/commit/eff6bd54cf6484932c712ed1e9435a08b44c33d2))
* **segment:** end a caption clause at a space before a personal pronoun ([#539](https://github.com/sokcuri/hdTrans/issues/539)) ([8ba9a2e](https://github.com/sokcuri/hdTrans/commit/8ba9a2e42fa4d2ec2c609d87ff7020358bc6a490))
* **segment:** give a kana left by a long reading back to the next word ([#533](https://github.com/sokcuri/hdTrans/issues/533)) ([928c22a](https://github.com/sokcuri/hdTrans/commit/928c22a58a8d16bcf049db2ceb8110087fc6061d))
* **segment:** keep short kana adjectives and the short やだ whole after nouns ([#561](https://github.com/sokcuri/hdTrans/issues/561)) ([40e8b8f](https://github.com/sokcuri/hdTrans/commit/40e8b8ff367637d919559f5f3683fe487e553564))
* **segment:** let an adverb take です, close a sentence at ≫ 》 】, and read a name before やん as a nickname ([#517](https://github.com/sokcuri/hdTrans/issues/517)) ([754d1fc](https://github.com/sokcuri/hdTrans/commit/754d1fc22330a97b8eca829bcb1be80522d524af))
* **segment:** read だって and たって before a space as going on, not as hearsay ([#590](https://github.com/sokcuri/hdTrans/issues/590)) ([1a34fc1](https://github.com/sokcuri/hdTrans/commit/1a34fc18d23099f419c39856e4edebdaa7683d86))
* **sense:** read スキ before に or で as 빈틈, and switch 兄 only on the line's own cue ([#605](https://github.com/sokcuri/hdTrans/issues/605)) ([c2c7930](https://github.com/sokcuri/hdTrans/commit/c2c79300d048ca80d0185bcc337951a546970865))
* **sound:** read a long mark inside a hiragana word as its vowel ([#549](https://github.com/sokcuri/hdTrans/issues/549)) ([6a2dfd7](https://github.com/sokcuri/hdTrans/commit/6a2dfd7f04c6eff6d0cb0da0c64b9fde5448aa29))
* **sound:** read baby talk, cat speech, long marks and hiragana loanwords as the words they spell ([#535](https://github.com/sokcuri/hdTrans/issues/535)) ([da8fbe0](https://github.com/sokcuri/hdTrans/commit/da8fbe02a94a0da53c37bd3cb3cc3e00c3d907ae))
* **sound:** read the ichidan potential said without its ら as られる ([#559](https://github.com/sokcuri/hdTrans/issues/559)) ([956e3a2](https://github.com/sokcuri/hdTrans/commit/956e3a243eedcd81dae8297c941d49ab542aa5d6))
* **sound:** read the Kansai へん after a kana stem of a verb as ない ([#563](https://github.com/sokcuri/hdTrans/issues/563)) ([ec344f5](https://github.com/sokcuri/hdTrans/commit/ec344f512b6efeeb9d3e92ff71835a7fb1534697))
* **sound:** read どうした after a て form and やだよ as phrases, and drop pause commas inside a unit ([#541](https://github.com/sokcuri/hdTrans/issues/541)) ([3db6f99](https://github.com/sokcuri/hdTrans/commit/3db6f9987201f5408b9b36a53f1517fd82a2cac1))
* **speech:** write old and role speech in 하오 and plain forms ([#513](https://github.com/sokcuri/hdTrans/issues/513)) ([b0b8e22](https://github.com/sokcuri/hdTrans/commit/b0b8e2232cd88436d85ef9ababa6917251b6634f))
* **spoken:** read a casual negative ねえ after a longer negative stem as ない ([#572](https://github.com/sokcuri/hdTrans/issues/572)) ([852ade2](https://github.com/sokcuri/hdTrans/commit/852ade2978beaa8b41f972ac14b451dfbae6829a))
* **spoken:** read Kansai やし, Kobe とう, なきゃなんない and かまへんで; rows for おめえ and Kansai set phrases ([#547](https://github.com/sokcuri/hdTrans/issues/547)) ([bee5159](https://github.com/sokcuri/hdTrans/commit/bee51590ef31c1fdee76e73375aa1de4b9aac459))
* **spoken:** read っす after verbs, ている and ます forms as a 해요체 end ([#569](https://github.com/sokcuri/hdTrans/issues/569)) ([66b3745](https://github.com/sokcuri/hdTrans/commit/66b3745bd34c9e5ba31c332e739f690cc1d45df3))
* **spoken:** read ていやがる as ている, the でやがる copula as です, and 承知 by its sense ([#557](https://github.com/sokcuri/hdTrans/issues/557)) ([c6d6219](https://github.com/sokcuri/hdTrans/commit/c6d6219b3b7101811b0c1d7513b519464a6e906d))
* **word:** read the form only one of two verbs on a stem takes; keep verb senses to their own conjugation ([#530](https://github.com/sokcuri/hdTrans/issues/530)) ([5d3416b](https://github.com/sokcuri/hdTrans/commit/5d3416b96f681dcdceb5a4dca6aabb67f3ef45d8))


### Performance Improvements

* **names:** keep the first-rune index of accepted names between lines ([#497](https://github.com/sokcuri/hdTrans/issues/497)) ([72f8a82](https://github.com/sokcuri/hdTrans/commit/72f8a82dff692287b7e65f38eedd4c7db34cedb8))
* **word:** check the source class first in MatchDictionary ([#501](https://github.com/sokcuri/hdTrans/issues/501)) ([3113963](https://github.com/sokcuri/hdTrans/commit/3113963a7bf2ebf4ae999b182fa1d872554501e5))
* **word:** read long runs of marks in linear time again ([#585](https://github.com/sokcuri/hdTrans/issues/585)) ([3848bcf](https://github.com/sokcuri/hdTrans/commit/3848bcf17325379cca3f54e0c52550b7db683fa3))
* **word:** remember atom values while trying construction rows ([#492](https://github.com/sokcuri/hdTrans/issues/492)) ([d61be53](https://github.com/sokcuri/hdTrans/commit/d61be533eb463ec058cc27d10eb3700fbc460faf))
* **word:** try the cheapest operands of construction conditions first ([#496](https://github.com/sokcuri/hdTrans/issues/496)) ([b456683](https://github.com/sokcuri/hdTrans/commit/b4566835b7327003c92dabb09e188b732a3bb2aa))

## [0.8.4](https://github.com/sokcuri/hdTrans/compare/v0.8.3...v0.8.4) (2026-11-04)


### Bug Fixes

* **compose:** keep the comma a word reads with it ([#474](https://github.com/sokcuri/hdTrans/issues/474)) ([c319b40](https://github.com/sokcuri/hdTrans/commit/c319b401580905f90237bddc15c4603953ef7360))
* **dict:** do not read 思う before より, 以上 or 通り as a topic verb after について ([#480](https://github.com/sokcuri/hdTrans/issues/480)) ([c5f5c6f](https://github.com/sokcuri/hdTrans/commit/c5f5c6f717c22083d7571a6b060912c8f6df6d23))
* **dict:** give frequent words their usual default reading ([#473](https://github.com/sokcuri/hdTrans/issues/473)) ([b9f5acd](https://github.com/sokcuri/hdTrans/commit/b9f5acd1027252c39f00bd17e9c596f4da35a6c4))
* **dict:** keep one negative after a してい read 하지 않다 ([#487](https://github.com/sokcuri/hdTrans/issues/487)) ([329ce2a](https://github.com/sokcuri/hdTrans/commit/329ce2a9f127242ea5fffb226544b8110117a9d4))
* **dict:** read critical misreadings of について, 巡る, きる, vocative よ and other constructions ([#462](https://github.com/sokcuri/hdTrans/issues/462)) ([b210727](https://github.com/sokcuri/hdTrans/commit/b2107270b58782a47d880e38aff80e19f2afb8fb))
* **dict:** read misglossed words of spoken lines ([#465](https://github.com/sokcuri/hdTrans/issues/465)) ([d0e29f3](https://github.com/sokcuri/hdTrans/commit/d0e29f398f414702e49c5e7ca3aa6322650cc3b7))
* **dict:** read misread words and set phrases such as 農具, 真っ直ぐ, 俺の中, 目を向ける ([#475](https://github.com/sokcuri/hdTrans/issues/475)) ([e24ef92](https://github.com/sokcuri/hdTrans/commit/e24ef9297c4cc0013d3c52c16a9bf2164290a503))
* **dict:** read the takeaway cry, the fight cheer and bare kana stems at line end ([#469](https://github.com/sokcuri/hdTrans/issues/469)) ([f07f14e](https://github.com/sokcuri/hdTrans/commit/f07f14e34e08323d91fdf1936d2cc8177d9d6c8c))
* **dict:** read the words and clause links the web novel examples misread ([#476](https://github.com/sokcuri/hdTrans/issues/476)) ([3f66a9d](https://github.com/sokcuri/hdTrans/commit/3f66a9d7ee3d0b74bdd73892dd32fe931e9415d0))
* **dict:** read the words and clause shapes the web examples misread ([#484](https://github.com/sokcuri/hdTrans/issues/484)) ([b48f70d](https://github.com/sokcuri/hdTrans/commit/b48f70d2e63aaf4e8520d1f8909322d7b91a8b5b))
* **dict:** read the words and constructions fresh news, novel and game lines misread ([#467](https://github.com/sokcuri/hdTrans/issues/467)) ([0938550](https://github.com/sokcuri/hdTrans/commit/09385505aa4cf02a737d47c3a38ca6b1d3e7ae94))
* **dict:** read the words and particles the narration examples misread ([#479](https://github.com/sokcuri/hdTrans/issues/479)) ([029af46](https://github.com/sokcuri/hdTrans/commit/029af4687df9e67615317338909762036bdaa07a))
* **dict:** read the words and senses the web examples misread ([#482](https://github.com/sokcuri/hdTrans/issues/482)) ([aaec244](https://github.com/sokcuri/hdTrans/commit/aaec2440e37c4228f2f94148d484e402f658e8c4))
* **dict:** read 事 after a verb as こと and fix particle, degree and quoting misreadings ([#472](https://github.com/sokcuri/hdTrans/issues/472)) ([26da037](https://github.com/sokcuri/hdTrans/commit/26da037b441c539ff4ac03a4d4c4cc7ed590a682))
* **dict:** spell katakana loanwords and foreign names as Korean readers write them ([#463](https://github.com/sokcuri/hdTrans/issues/463)) ([3bce04d](https://github.com/sokcuri/hdTrans/commit/3bce04d7db711ee312bb002330c3432680582193))
* **dict:** write つ as 츠 and later plain stops aspirated in every dictionary row ([#481](https://github.com/sokcuri/hdTrans/issues/481)) ([1a9ea43](https://github.com/sokcuri/hdTrans/commit/1a9ea43000b66de4b3dd6a32b4300c2716fb9054))
* **grammar:** read the quotes, endings and set forms the web examples broke ([#483](https://github.com/sokcuri/hdTrans/issues/483)) ([0bca491](https://github.com/sokcuri/hdTrans/commit/0bca491e10d5fa1cdf9f497f4bce193dc384a4fb))
* **grammar:** read じゃなく, 駄目か, ちゃう？, なんか, するに and the の before phrase verbs ([#477](https://github.com/sokcuri/hdTrans/issues/477)) ([30b8c50](https://github.com/sokcuri/hdTrans/commit/30b8c502a9498317d51a9137acd999ec8eda9182))
* **output:** keep the comma an ichidan or passive stem takes as its te ([#471](https://github.com/sokcuri/hdTrans/issues/471)) ([ccd08b7](https://github.com/sokcuri/hdTrans/commit/ccd08b748a2146f3285de3a6597a0769bde7ae60))
* **output:** put the adverb of a compound verb before the verb of a multi-word target ([#470](https://github.com/sokcuri/hdTrans/issues/470)) ([57bf417](https://github.com/sokcuri/hdTrans/commit/57bf417ef5a36482d236448b29544971b7082672))
* **release:** read the web examples, loanwords and Japanese readings more naturally ([a9e8b43](https://github.com/sokcuri/hdTrans/commit/a9e8b43045ab6e63f32a564869eb29e6e935b8eb))
* **rules:** end spoken sentences at phrase spaces and bare ないと ([#466](https://github.com/sokcuri/hdTrans/issues/466)) ([d4b2a25](https://github.com/sokcuri/hdTrans/commit/d4b2a2598e0a9f249ffaa476653efeebc0cc7806))
* **rules:** keep くれよ in mid-sentence and read よほど…ない限り as 있지 않으면 ([#486](https://github.com/sokcuri/hdTrans/issues/486)) ([6bbc19f](https://github.com/sokcuri/hdTrans/commit/6bbc19fd08d138717c5b6b7e9686e95be93a5d50))
* **rules:** read one-word negatives and dialect んと before a bare ないと as obligation ([#478](https://github.com/sokcuri/hdTrans/issues/478)) ([0eb04f8](https://github.com/sokcuri/hdTrans/commit/0eb04f87b349f204f4d33f9c9860a0ded477de07))
* **rules:** read report phrases in news lines ([#464](https://github.com/sokcuri/hdTrans/issues/464)) ([c07dd37](https://github.com/sokcuri/hdTrans/commit/c07dd37663a3724b9c8ab88f80f9c433c62e3a3f))
* **sound:** drop the みー sound row ([#488](https://github.com/sokcuri/hdTrans/issues/488)) ([97b75f1](https://github.com/sokcuri/hdTrans/commit/97b75f1132b488418a1bab55ff546aac62fd2982))
* **sound:** open an utterance after an interjection and its comma ([#485](https://github.com/sokcuri/hdTrans/issues/485)) ([6a04aab](https://github.com/sokcuri/hdTrans/commit/6a04aabc79431cec0b26bdfb98bf6b6d7774b3c1))
* **sound:** read drawls after kanji, spaced stutters, clipped volitionals and drawn objects ([#468](https://github.com/sokcuri/hdTrans/issues/468)) ([9a5aab9](https://github.com/sokcuri/hdTrans/commit/9a5aab98e7dfc9e44f30d060638bd5196e10d2c6))

## [0.8.3](https://github.com/sokcuri/hdTrans/compare/v0.8.2...v0.8.3) (2026-11-03)


### Bug Fixes

* **dict:** narrow construction rows the release review flagged and keep the drawn ええ of adjectives ([#459](https://github.com/sokcuri/hdTrans/issues/459)) ([b4239ae](https://github.com/sokcuri/hdTrans/commit/b4239ae984c0bb7a0a95e4ccaf1428630c96b79f))
* **dict:** read adjective そうな as -어 보이는 and the words the fantasy example and three issues misread ([#455](https://github.com/sokcuri/hdTrans/issues/455)) ([b5e42c4](https://github.com/sokcuri/hdTrans/commit/b5e42c4e1ebe092b7bbb1b093556db376e326035))
* **dict:** read novel lines the web examples misread: 降りしきる, 差し出す, 筈, と分かる and more ([#442](https://github.com/sokcuri/hdTrans/issues/442)) ([2fcc66d](https://github.com/sokcuri/hdTrans/commit/2fcc66d5e0568724e720317c001c145fe0f60ff4))
* **dict:** read the words the dahliya and monologue examples misread ([#456](https://github.com/sokcuri/hdTrans/issues/456)) ([c472947](https://github.com/sokcuri/hdTrans/commit/c47294777e51fbf924ef4fa1edc74feefc2f7fdd))
* **dict:** read the words the farming, dialogue and game-voice examples misread ([#458](https://github.com/sokcuri/hdTrans/issues/458)) ([52757bc](https://github.com/sokcuri/hdTrans/commit/52757bc22141699eb9fd27c755a9da5c47c97d77))
* **dict:** read the words the hamefura and deathmarch examples misread ([#453](https://github.com/sokcuri/hdTrans/issues/453)) ([e7060ad](https://github.com/sokcuri/hdTrans/commit/e7060ad28e4ee32ba436bcbbdfd0e25f622eda29))
* **dict:** read the words the koushaku, loop7 and tensura examples misread ([#452](https://github.com/sokcuri/hdTrans/issues/452)) ([5ba3e32](https://github.com/sokcuri/hdTrans/commit/5ba3e32ff9785d98cbd579b4d8200e35314c9f5f))
* **dict:** read the words the monologue and alya examples misread ([#457](https://github.com/sokcuri/hdTrans/issues/457)) ([f5f6720](https://github.com/sokcuri/hdTrans/commit/f5f6720b1f78e0618246c0f5434e5d722dd251c1))
* **dict:** read くべる, 窪み, 募る, 負う, kana どの and 器が大きい by their sense ([#427](https://github.com/sokcuri/hdTrans/issues/427)) ([73f0705](https://github.com/sokcuri/hdTrans/commit/73f0705bd0071bafe8719294dbcd8606032a55e6))
* **dict:** write つ as 츠 and later plain stops aspirated in Japanese readings ([#440](https://github.com/sokcuri/hdTrans/issues/440)) ([d40184c](https://github.com/sokcuri/hdTrans/commit/d40184c1a80895bc0a55f37a79a0091d14701c67))
* **grammar:** drop the stiff 의 before place nouns, after materials and after state mimetics ([#430](https://github.com/sokcuri/hdTrans/issues/430)) ([73fb4de](https://github.com/sokcuri/hdTrans/commit/73fb4dea135aa9c51b48f4c7c8cf2691b2055996))
* **grammar:** quote the copula with 라고, read なんじゃと思う, Nとしてしまう and na-adjective といったところだ ([#432](https://github.com/sokcuri/hdTrans/issues/432)) ([e394649](https://github.com/sokcuri/hdTrans/commit/e394649eabc366792361a6f02202e3080a1a42d8))
* **grammar:** read a keigo invitation ませんか as 합쇼 with -시- ([#450](https://github.com/sokcuri/hdTrans/issues/450)) ([b4bce78](https://github.com/sokcuri/hdTrans/commit/b4bce781ddbaf61a157cab6e2e4720e181ae93c2))
* **grammar:** read a person's に before 分かる and できる as the subject, and 誰にも before a denial as 아무도 ([#446](https://github.com/sokcuri/hdTrans/issues/446)) ([015828e](https://github.com/sokcuri/hdTrans/commit/015828e126b063edc26a38ec30461102d0e36710))
* **grammar:** read imperative ってば, なよっ, なんと before saying, Vはした and passive かねない ([#428](https://github.com/sokcuri/hdTrans/issues/428)) ([71593f7](https://github.com/sokcuri/hdTrans/commit/71593f758ec7daeac96b319871583b9f7ffb6c68))
* **grammar:** read permission ていい and なくていい as 되다, relief なくてよかった as 다행이다 ([#435](https://github.com/sokcuri/hdTrans/issues/435)) ([81a7e18](https://github.com/sokcuri/hdTrans/commit/81a7e18dcb568980f30279c14ea3f0ae1f17191d))
* **grammar:** read the Kansai negative before で, がな and でも, なんや, ええ, よな after an imperative and さ after a pronoun ([#441](https://github.com/sokcuri/hdTrans/issues/441)) ([9e43507](https://github.com/sokcuri/hdTrans/commit/9e43507f9777058c1185d3509e2b90bae8879818))
* **grammar:** read the lines the saint, rebuild and koushaku examples misread ([#451](https://github.com/sokcuri/hdTrans/issues/451)) ([78bc6d4](https://github.com/sokcuri/hdTrans/commit/78bc6d4e7267dda34f9730007350be1953def8b2))
* **grammar:** read the negative after 必ずしも as partial negation ([#443](https://github.com/sokcuri/hdTrans/issues/443)) ([28fa7f9](https://github.com/sokcuri/hdTrans/commit/28fa7f96a2fb6917c922db0fa2b0e6e87423429c))
* **grammar:** read the old negative せん, せぬ and へん after a verb or a noun of an act as a negative ([#436](https://github.com/sokcuri/hdTrans/issues/436)) ([13b7a38](https://github.com/sokcuri/hdTrans/commit/13b7a387fdab94c9bbd84c765d567980c1e15c06))
* **grammar:** read あまり before a negative as 별로 and the words the bookworm and kusuriya examples misread ([#454](https://github.com/sokcuri/hdTrans/issues/454)) ([a130b4e](https://github.com/sokcuri/hdTrans/commit/a130b4e0c8ab29903ff603d9f3c68ce7a3abfbea))
* **grammar:** read から after a thing as 에서 before taking-out and seeing verbs, and after a time as 부터 ([#433](https://github.com/sokcuri/hdTrans/issues/433)) ([ac3c2cd](https://github.com/sokcuri/hdTrans/commit/ac3c2cdb5996f662407318fd503546b526ce1d5c))
* **grammar:** read しまう after an adverb as 넣다, weather 晴れている as 맑다 and the godan causative-passive ([#439](https://github.com/sokcuri/hdTrans/issues/439)) ([560bf43](https://github.com/sokcuri/hdTrans/commit/560bf431e5a35e3dbafffbd40bb753592d4fd02c))
* **grammar:** read で after a counted group of people as 이서, and と after a count before a noun as 와/과 ([#448](https://github.com/sokcuri/hdTrans/issues/448)) ([0f238a5](https://github.com/sokcuri/hdTrans/commit/0f238a50dec965382131a9899bb9cabe97476d5d))
* **grammar:** read なる after a na-adjective as -어지다 and its ならない as the negative of なる ([#438](https://github.com/sokcuri/hdTrans/issues/438)) ([444c5e6](https://github.com/sokcuri/hdTrans/commit/444c5e699ac12eb99bae199e8573584771b4b309))
* **grammar:** read 気づかれる as 들키다 and the て form of a forced causative-passive as -어서 ([#449](https://github.com/sokcuri/hdTrans/issues/449)) ([37ee95a](https://github.com/sokcuri/hdTrans/commit/37ee95a285702535bd9ec342b1cb6f44573b42a9))
* **number:** count with Korean units, not 체 or word readings ([#434](https://github.com/sokcuri/hdTrans/issues/434)) ([402fb87](https://github.com/sokcuri/hdTrans/commit/402fb87695f6ccb40fdf927cc27734a84b15e39d))
* **number:** count 体 after a kanji numeral natively, keep の before a noun after a count, read もう一日 as 하루 더 ([#431](https://github.com/sokcuri/hdTrans/issues/431)) ([493ac25](https://github.com/sokcuri/hdTrans/commit/493ac25c5b313f4f2d9a15d2c81eb72ff0f9494e))
* **release:** read the words the web novel examples misread and the Kansai, keigo and count forms ([ef21560](https://github.com/sokcuri/hdTrans/commit/ef21560c0e3d063a966b1c52c05adbfe354a7d00))
* **segment:** keep kana words whole after a shorter word, counters before くらい and mimetics before する ([#429](https://github.com/sokcuri/hdTrans/issues/429)) ([4ada20f](https://github.com/sokcuri/hdTrans/commit/4ada20f5f6010d09cb8738f9b541c1edaa47c66b))

## [0.8.2](https://github.com/sokcuri/hdTrans/compare/v0.8.1...v0.8.2) (2026-11-02)


### Bug Fixes

* **dict:** read misread novel words, counters and kana verb splits by their sense ([#424](https://github.com/sokcuri/hdTrans/issues/424)) ([8b80499](https://github.com/sokcuri/hdTrans/commit/8b80499c37fa4e26f1c17906899aa4956235d2b4))
* **grammar:** read である after a nominalizer as the copula ([#422](https://github.com/sokcuri/hdTrans/issues/422)) ([36b9e9b](https://github.com/sokcuri/hdTrans/commit/36b9e9b1d9e1ec345355866b49ba8d73abb287bc))
* **grammar:** read と before laughing, saying or nodding as a quotation ([#423](https://github.com/sokcuri/hdTrans/issues/423)) ([feb6aae](https://github.com/sokcuri/hdTrans/commit/feb6aae7078f0b050dc98a623569ea5c4b27246c))
* **release:** read である as the copula, quote laughs and thoughts with と, and fix counters and kana verb splits ([d2c3296](https://github.com/sokcuri/hdTrans/commit/d2c3296e1181fce8f043394fdfb2402d0c41286f))

## [0.8.1](https://github.com/sokcuri/hdTrans/compare/v0.8.0...v0.8.1) (2026-11-01)


### Bug Fixes

* **compose:** read a noun whose Korean is a verb made a noun as that verb before する ([#417](https://github.com/sokcuri/hdTrans/issues/417)) ([b48b12f](https://github.com/sokcuri/hdTrans/commit/b48b12fc58a72f36dcaaa98623ee4586630e64c7))
* **dict:** choose senses by a same-clause noun and correct misread glosses ([#404](https://github.com/sokcuri/hdTrans/issues/404)) ([ff4bcd7](https://github.com/sokcuri/hdTrans/commit/ff4bcd716683eab28f59f6864087b1b7d280391d))
* **dict:** choose verb senses by their argument and correct everyday glosses ([#403](https://github.com/sokcuri/hdTrans/issues/403)) ([26401f2](https://github.com/sokcuri/hdTrans/commit/26401f2234ddcbd7a499a3a6b0427288e419fb28))
* **dict:** narrow local rules that ignored their neighbour ([#405](https://github.com/sokcuri/hdTrans/issues/405)) ([c0e3f8e](https://github.com/sokcuri/hdTrans/commit/c0e3f8e063477db409c93b941eb40fe42b5bbb7e))
* **dict:** read はだか, はみ出る, に仕える, 今ほど and other misglossed words by their sense ([#410](https://github.com/sokcuri/hdTrans/issues/410)) ([1bb7eb1](https://github.com/sokcuri/hdTrans/commit/1bb7eb1e40c20071727967e8bbc67ad71c8b4070))
* **dict:** read ポート as 포트, モメる as 다투다 and fix misspelled loanword glosses ([#409](https://github.com/sokcuri/hdTrans/issues/409)) ([8eaeda7](https://github.com/sokcuri/hdTrans/commit/8eaeda785201049f49ad03268f4151442562177f))
* **dict:** read 丸見えだ as 훤히 들여다보인다, 誰しもが as 누구나 and 捩じ込む as 쑤셔 넣다 ([#412](https://github.com/sokcuri/hdTrans/issues/412)) ([0baec83](https://github.com/sokcuri/hdTrans/commit/0baec83dab6a4b31cbbcf446f896df89371cf04b))
* **dict:** read 名をはせる, 無碍に, 何泊 and 前が見える by their sense ([#414](https://github.com/sokcuri/hdTrans/issues/414)) ([46f708c](https://github.com/sokcuri/hdTrans/commit/46f708c62b6e25ed5339299133999fdbd9048be9))
* **dict:** read 打つ with a sword as 벼리다 and 辛い with smells and tastes as 맵다 ([#413](https://github.com/sokcuri/hdTrans/issues/413)) ([d2c2af8](https://github.com/sokcuri/hdTrans/commit/d2c2af818e81183b13f83e59ee2ce61fc3e70090))
* **dict:** read 訳が分からない as 영문을 모르다 and 訳も分からず as 영문도 모른 채 ([#411](https://github.com/sokcuri/hdTrans/issues/411)) ([95c7363](https://github.com/sokcuri/hdTrans/commit/95c7363f926e0bdfbf853461bc6e3c0f8844b506))
* **dict:** spell misspelled loanword glosses and read misglossed 一 words by their sense ([#408](https://github.com/sokcuri/hdTrans/issues/408)) ([86f9963](https://github.com/sokcuri/hdTrans/commit/86f9963347430656f70749e1603abc1b7dc302b5))
* **grammar:** read それでいい, これでいい, ここでいい as 그거면, 이거면, 여기면 되다 ([#402](https://github.com/sokcuri/hdTrans/issues/402)) ([5a8871e](https://github.com/sokcuri/hdTrans/commit/5a8871e2873f0969ec1ea3772ba53ab8ddcaa91d))
* **grammar:** って contractions, concessive たって and embedded questions ([#406](https://github.com/sokcuri/hdTrans/issues/406)) ([1f2046a](https://github.com/sokcuri/hdTrans/commit/1f2046aebe31095f199f60fccbd2389293d0c822))
* **packs:** keep the Korean verb a voice row writes against sense rows ([#418](https://github.com/sokcuri/hdTrans/issues/418)) ([48697be](https://github.com/sokcuri/hdTrans/commit/48697be2ec8ba9e73305f93f954d6ee23c5e51d1))
* **release:** read それでいい as 그거면 돼, spoken って and Kansai forms, and verb senses by their context ([57cbe6a](https://github.com/sokcuri/hdTrans/commit/57cbe6a3c18aba26283ee2d2eb4695c973554712))
* **rewrites:** read a mimetic or adverb with した before a noun as its adjective ([#416](https://github.com/sokcuri/hdTrans/issues/416)) ([350a0f9](https://github.com/sokcuri/hdTrans/commit/350a0f9bb53a60ee38885f233ced0d534bedf014))
* round 2 classes (Kansai negatives, misread words, しか segmentation) ([#407](https://github.com/sokcuri/hdTrans/issues/407)) ([2ff1295](https://github.com/sokcuri/hdTrans/commit/2ff12952f177483005239b78e7c574bbbd8fc458))
* round 3 classes (next-word kana, emphatic spellings, garbled words, spoken contractions) ([#415](https://github.com/sokcuri/hdTrans/issues/415)) ([c8c90ea](https://github.com/sokcuri/hdTrans/commit/c8c90ea8e70674b74ea50663be2435076b6d608e))

## [0.8.0](https://github.com/sokcuri/hdTrans/compare/v0.7.6...v0.8.0) (2026-11-01)


### Features

* **dict:** read lexical collocations by the word they pair with ([#323](https://github.com/sokcuri/hdTrans/issues/323)) ([d95b466](https://github.com/sokcuri/hdTrans/commit/d95b466df4c4c3673071c23fa9730d1c20d13942))
* **j2k:** read Anemone's AneDic.txt as a user dictionary inside Anemone ([#399](https://github.com/sokcuri/hdTrans/issues/399)) ([1aeeaac](https://github.com/sokcuri/hdTrans/commit/1aeeaac448a7fa1e531ca426ea348379dd806535))
* **names:** a name list for one document ([#327](https://github.com/sokcuri/hdTrans/issues/327)) ([9c5bd55](https://github.com/sokcuri/hdTrans/commit/9c5bd55413682636568375cab36e8c31656ac037))
* **names:** read name lists everywhere: user folders, J2KEngine, npm and web ([#398](https://github.com/sokcuri/hdTrans/issues/398)) ([1821d62](https://github.com/sokcuri/hdTrans/commit/1821d622b10753c23e3340194c6174bf6cd699a7))
* **packs:** a voice row writes the particle of its agent phrase ([#337](https://github.com/sokcuri/hdTrans/issues/337)) ([25f7693](https://github.com/sokcuri/hdTrans/commit/25f7693ac3d58fd9c6697d0fe82ac0882b58062e))
* **packs:** apply colloc rows over the words of a pattern ([#316](https://github.com/sokcuri/hdTrans/issues/316)) ([bfcac92](https://github.com/sokcuri/hdTrans/commit/bfcac921612d3b1ebd8fc7db48dd0c624e387f39))
* **packs:** choose verb senses by the class of their arguments ([#330](https://github.com/sokcuri/hdTrans/issues/330)) ([56e9922](https://github.com/sokcuri/hdTrans/commit/56e99227a9be3c8d9cfb2fa65ebd0a1d8810fea7))
* **packs:** override one decision slot of a word from pack rows ([#315](https://github.com/sokcuri/hdTrans/issues/315)) ([5997d46](https://github.com/sokcuri/hdTrans/commit/5997d46ba77b4026c0044d6c5c9932059e1f6d23))
* **packs:** read attachment annotations from a provider ([#338](https://github.com/sokcuri/hdTrans/issues/338)) ([9ed5c76](https://github.com/sokcuri/hdTrans/commit/9ed5c766a5d74de4e4f9613f29c36e3b0a7fa90c))
* **packs:** read collocations and idioms as one phrase ([#347](https://github.com/sokcuri/hdTrans/issues/347)) ([67797cf](https://github.com/sokcuri/hdTrans/commit/67797cfe64438ccf99a14ef5df2a4f45e2a607aa))
* **register:** set the speech level of dialogue lines ([#320](https://github.com/sokcuri/hdTrans/issues/320)) ([5fdf72a](https://github.com/sokcuri/hdTrans/commit/5fdf72ad235a484162b02776678950a09e6d1af4))
* **register:** speech_levels auto|keep and a report of the changed lines ([#325](https://github.com/sokcuri/hdTrans/issues/325)) ([5f98060](https://github.com/sokcuri/hdTrans/commit/5f980606872fd249b71ac1f5d6e04fc417978d69))
* **release:** set the speech level of dialogue, read construction chains and take a document name list ([a13cfe7](https://github.com/sokcuri/hdTrans/commit/a13cfe79691fc2dff1eb57c5a6245c4bcbf8123e))


### Bug Fixes

* **cli:** speech-levels in any case, clean report rows and an environment error of its own ([#328](https://github.com/sokcuri/hdTrans/issues/328)) ([968caef](https://github.com/sokcuri/hdTrans/commit/968caefce1de6dc6db9ff9ecb1e742d2d5937d9c))
* **compose:** write an adverb read from a noun apart from the noun after it ([#356](https://github.com/sokcuri/hdTrans/issues/356)) ([d39b184](https://github.com/sokcuri/hdTrans/commit/d39b184c9368e7e881707fa2db177daa679e6141))
* **cx:** read clause chains — ことになる after adjectives, というのに, なのですか, そうみたい, もんじゃない and ようとも ([#392](https://github.com/sokcuri/hdTrans/issues/392)) ([c821378](https://github.com/sokcuri/hdTrans/commit/c8213782f70dddcfe9b2acada958780ffe4b670b))
* **cx:** read clause chains — だろうに, final だろうが, はず + のに, てるかも, ってだけ and seven more ([#357](https://github.com/sokcuri/hdTrans/issues/357)) ([081ca29](https://github.com/sokcuri/hdTrans/commit/081ca29601f25713e3de1fcb8c37ce498a8bcad8))
* **cx:** read clause chains — といったところ, と同時に, だけ無駄, にもなる, ほどでもない and eight more ([#381](https://github.com/sokcuri/hdTrans/issues/381)) ([f7fc8af](https://github.com/sokcuri/hdTrans/commit/f7fc8af5be568568a5bde60f10557934c548ab85))
* **cx:** read clause links and fixed constructions from the chain ([#339](https://github.com/sokcuri/hdTrans/issues/339)) ([e681eea](https://github.com/sokcuri/hdTrans/commit/e681eea59c0a41ceb279c426a27534cfbad74a59))
* **cx:** read ending and auxiliary chains — purpose ため, だろうけど, ってのは, ようと, もんね, てはダメ ([#332](https://github.com/sokcuri/hdTrans/issues/332)) ([2a33e1e](https://github.com/sokcuri/hdTrans/commit/2a33e1e53008804216b1a48952bf56906483ada1))
* **cx:** read ending and modality chains — ところだった, かのよう, そうになる, つもり, としか and five more ([#340](https://github.com/sokcuri/hdTrans/issues/340)) ([37abecd](https://github.com/sokcuri/hdTrans/commit/37abecd69ea2a3a5afa4dc787139070f9562e98a))
* **cx:** read local constructions from the chain — にしろ, かと思うと, つつある, ばよかった, くらいなら and seven more ([#343](https://github.com/sokcuri/hdTrans/issues/343)) ([6ce8f20](https://github.com/sokcuri/hdTrans/commit/6ce8f2040ee788ee34b5746b3a2ba0b22e9dda73))
* **cx:** read plain んだが as -는데 and よろしくない as 좋지 않다 ([#360](https://github.com/sokcuri/hdTrans/issues/360)) ([3a371e2](https://github.com/sokcuri/hdTrans/commit/3a371e2a376b74b51971ddedd37fbd46fab7137e))
* **cx:** read ten clause chains — たばかり, ことか, べきか, ことに, こそが, てさえ and four more ([#345](https://github.com/sokcuri/hdTrans/issues/345)) ([ffa7a78](https://github.com/sokcuri/hdTrans/commit/ffa7a781b2001f819fbb004c6c4976a04d1dfc1c))
* **cx:** read しかけた, ようともがく, ならいい, lone なんだろう, にしちゃ and 気が付いたら past the splits that broke them ([#394](https://github.com/sokcuri/hdTrans/issues/394)) ([254d3cb](https://github.com/sokcuri/hdTrans/commit/254d3cb2da9f7d7af8aa1c047d89085aaed721a0))
* **cx:** read 一緒 as 마찬가지, その先 as 그 뒤, adjective+ところ as 면, すごい as 엄청 and two more by context ([#368](https://github.com/sokcuri/hdTrans/issues/368)) ([8d2b255](https://github.com/sokcuri/hdTrans/commit/8d2b255075aae4c4b5b83caf37bc3840222e898a))
* **cx:** read 離れたところで as the place, not the concessive 봤자 ([#395](https://github.com/sokcuri/hdTrans/issues/395)) ([0df5833](https://github.com/sokcuri/hdTrans/commit/0df58331cc686f6affe0bc3386d8a16dba938f1a))
* **dict:** drop catalogue numbers that name rows wrote before the name ([#367](https://github.com/sokcuri/hdTrans/issues/367)) ([e78b7a4](https://github.com/sokcuri/hdTrans/commit/e78b7a4b997ff2001eaa1dba66c0e9c7bdc4d753))
* **dict:** read falling compound verbs and voice, drink, scolding and battle senses as phrases ([#369](https://github.com/sokcuri/hdTrans/issues/369)) ([37d9407](https://github.com/sokcuri/hdTrans/commit/37d94075ced00659ae02c7e935109f9a8aa51b8f))
* **dict:** read mined verb and adjective faults at their rows, pairs and auxiliaries ([#344](https://github.com/sokcuri/hdTrans/issues/344)) ([5dbb5d4](https://github.com/sokcuri/hdTrans/commit/5dbb5d4fef1842ab964d84df459cce219ccf07c9))
* **dict:** read missing everyday words and kana かく by their sense ([#361](https://github.com/sokcuri/hdTrans/issues/361)) ([ce18de0](https://github.com/sokcuri/hdTrans/commit/ce18de017bd1e1892b0ebbe60fe32735b1476c0a))
* **dict:** read passives with a Korean passive verb without a doubled 어지다 ([#362](https://github.com/sokcuri/hdTrans/issues/362)) ([724928b](https://github.com/sokcuri/hdTrans/commit/724928b1d2dc0e3c5b181cd725bbc5400b769a26))
* **dict:** read set phrases, compound verbs and wrong default glosses as their Korean ([#321](https://github.com/sokcuri/hdTrans/issues/321)) ([199fe81](https://github.com/sokcuri/hdTrans/commit/199fe817f6deb6cbd1ad52cf8f373e03a5b4ec85))
* **dict:** read Sino-Korean readings, wrong senses and name-read words as the Korean words they are ([#378](https://github.com/sokcuri/hdTrans/issues/378)) ([c6d32b5](https://github.com/sokcuri/hdTrans/commit/c6d32b50b82ccec1e38c9ee19a819f5c91c7cfcc))
* **dict:** read ten collocations as one phrase — 行動にでる, 元気でやる, 縁あって and more ([#351](https://github.com/sokcuri/hdTrans/issues/351)) ([6fdf6e5](https://github.com/sokcuri/hdTrans/commit/6fdf6e52e03ccca19f06a5501885f29f60eed399))
* **dict:** read verbs and adjectives by their pair, construction and place, and a harming てやる as a threat ([#336](https://github.com/sokcuri/hdTrans/issues/336)) ([eec7fbe](https://github.com/sokcuri/hdTrans/commit/eec7fbe152bc65e11e9eaae2685ba84b3b13a26d))
* **dict:** read wrongly glossed slang and variant words by their sense ([#374](https://github.com/sokcuri/hdTrans/issues/374)) ([67baf47](https://github.com/sokcuri/hdTrans/commit/67baf47207246dd385fbe1aa71039e2d2bc9a0a4))
* **dict:** read コンバート as 컨버트, おざなり as 무성의하다, おたから as 보물 and 25 more mis-glossed kana words ([#385](https://github.com/sokcuri/hdTrans/issues/385)) ([139a6b8](https://github.com/sokcuri/hdTrans/commit/139a6b88a68468373020adce9ee60b2f7298db62))
* **dict:** read ぬ限り, the といい wish, お〜になる and ten more constructions ([#365](https://github.com/sokcuri/hdTrans/issues/365)) ([ccd90ae](https://github.com/sokcuri/hdTrans/commit/ccd90ae78feee93131f3ee70648d39b9f288a308))
* **dict:** read ビジネスマン, パンサー, フォルティシモ and other katakana loanwords with their right Korean ([#390](https://github.com/sokcuri/hdTrans/issues/390)) ([13c2c09](https://github.com/sokcuri/hdTrans/commit/13c2c096e72a636032bab3238a2e1d1cd1adbe80))
* **dict:** read 不足により, いとも容易く, 御用達 and the noun 語らい as words ([#350](https://github.com/sokcuri/hdTrans/issues/350)) ([1befb21](https://github.com/sokcuri/hdTrans/commit/1befb21819b4f5df7808f3a2856e8ebe0d98bddf))
* **dict:** read 受け方, kana けっかい, 取りつける and あとをたたない with their right Korean ([#379](https://github.com/sokcuri/hdTrans/issues/379)) ([e5af5e6](https://github.com/sokcuri/hdTrans/commit/e5af5e6e5e89a30be29722319fdf413615e7af41))
* **dict:** read 嫁姑, 奇才, 好天, 好手, 好球, 太洋 and 好々爺 by their meaning ([#387](https://github.com/sokcuri/hdTrans/issues/387)) ([090eae3](https://github.com/sokcuri/hdTrans/commit/090eae393d6c0c32d93b7758ed7d7b98dedfad41))
* **dict:** read 建売, 弁舌, 弓師, 後書き, 恭順 and other misglossed nouns with their right Korean ([#388](https://github.com/sokcuri/hdTrans/issues/388)) ([fc98227](https://github.com/sokcuri/hdTrans/commit/fc9822737d16dea27771b2dbe006bc8704fbfd84))
* **dict:** read 掴まる, 果たす, 沈める, 融通が利かない and 長い付き合い by their objects and cues ([#373](https://github.com/sokcuri/hdTrans/issues/373)) ([2f1a2bb](https://github.com/sokcuri/hdTrans/commit/2f1a2bb860b1d65b38dabee9efff78ccff6b3903))
* **dict:** read 晴れる by its subject — 걷히다 for smoke and mist, 트이다 for sight, 풀리다 for doubt, 밝아지다 for a face ([#370](https://github.com/sokcuri/hdTrans/issues/370)) ([6bbe9d4](https://github.com/sokcuri/hdTrans/commit/6bbe9d4790886a1810520219bede25173944a3f5))
* **dict:** read 気がする, 声が上がる, 名前を挙げる and eight more by their partner word ([#371](https://github.com/sokcuri/hdTrans/issues/371)) ([62b5dce](https://github.com/sokcuri/hdTrans/commit/62b5dce9808318f6ebe4d17cf9d7066a3490cfbe))
* **dict:** read 食い荒らす, 骨張る, 飛越す and eight food and animal nouns by their meaning ([#389](https://github.com/sokcuri/hdTrans/issues/389)) ([6ccdaf2](https://github.com/sokcuri/hdTrans/commit/6ccdaf2028e605303fba32cec8621b12a557b7f0))
* **dict:** spell katakana loanword nouns by the loanword rules and read ナット as 너트 beside fastening verbs ([#380](https://github.com/sokcuri/hdTrans/issues/380)) ([2d9d833](https://github.com/sokcuri/hdTrans/commit/2d9d833a025b4bef78b3672f05335bfaa2038ab9))
* **dict:** spell ブレンダー, ペンチ, ホッケー and other loanword rows right, read ボール盤 as 드릴링 머신 ([#382](https://github.com/sokcuri/hdTrans/issues/382)) ([05ca4e8](https://github.com/sokcuri/hdTrans/commit/05ca4e80e833b590ee362ddb4c9d4b4f5d0a6ac5))
* **dict:** write loanword glosses such as ピクルス, ファインプレー, ブレンダー and ブルゾン in their Korean spelling ([#376](https://github.com/sokcuri/hdTrans/issues/376)) ([e872717](https://github.com/sokcuri/hdTrans/commit/e872717505a101cb5d378be6d676a6b250333235))
* **dict:** write loanwords by their standard spelling and read お品書き, お流れ, かきわける and メドが立つ by their sense ([#383](https://github.com/sokcuri/hdTrans/issues/383)) ([cfb0993](https://github.com/sokcuri/hdTrans/commit/cfb09931584cd0bb5535b9318234ec2cca532b3f))
* **dict:** write misspelled and wrong-sense loanword glosses as マゾヒズム → 마조히즘, マダニ → 진드기, モールス → 모스 ([#377](https://github.com/sokcuri/hdTrans/issues/377)) ([ec26738](https://github.com/sokcuri/hdTrans/commit/ec267380cd400cbeaeb84f4793c77ef1987ddf03))
* **dict:** write misspelled loanword tech terms by their standard spelling, and read おりもの, 怨敵, ノスタルジック by their sense ([#384](https://github.com/sokcuri/hdTrans/issues/384)) ([df61046](https://github.com/sokcuri/hdTrans/commit/df6104617ef1b78af6b0ae29d9bf4d51773cda68))
* **dict:** write the Sino-Korean reading of 熟, 戊, 舵, 虞 and eight more kanji rows ([#363](https://github.com/sokcuri/hdTrans/issues/363)) ([5e5f642](https://github.com/sokcuri/hdTrans/commit/5e5f6425b8a7ec93505a1f1c97a9b24a4f1b7586))
* **grammar:** keep the quote verbs of QuoteTo after the PastSequence review fix ([#393](https://github.com/sokcuri/hdTrans/issues/393)) ([e45f262](https://github.com/sokcuri/hdTrans/commit/e45f2629ae8a0a0bd93ef18c81723ad4b4aef041))
* **grammar:** narrow the と and たら sequence of PastSequence after review ([#391](https://github.com/sokcuri/hdTrans/issues/391)) ([f969fc5](https://github.com/sokcuri/hdTrans/commit/f969fc59c704b4e5b99fcf49dfbfda3311447fd5))
* **grammar:** read clause-internal negatives by their function ([#331](https://github.com/sokcuri/hdTrans/issues/331)) ([7bfaa2a](https://github.com/sokcuri/hdTrans/commit/7bfaa2aa8c279d75d5d150f170845d4f301b3bc5))
* **grammar:** read と and たら before a past event as a step, not 면 ([#386](https://github.com/sokcuri/hdTrans/issues/386)) ([f223233](https://github.com/sokcuri/hdTrans/commit/f2232336a9268e49bebe6119999048934286c1f3))
* **grammar:** read 見受けられる as the spontaneous 보이다, not a potential of 판단하다 ([#352](https://github.com/sokcuri/hdTrans/issues/352)) ([0e57e00](https://github.com/sokcuri/hdTrans/commit/0e57e0024868ee931b4fa97851b279616a092ce9))
* **gui:** apply speech_levels from the settings ([#396](https://github.com/sokcuri/hdTrans/issues/396)) ([9193286](https://github.com/sokcuri/hdTrans/commit/91932862fb91b5a959d4b25f549650c59090b793))
* **lookup:** read kana spellings of kanji words as those words ([#317](https://github.com/sokcuri/hdTrans/issues/317)) ([3bef96f](https://github.com/sokcuri/hdTrans/commit/3bef96fa2dc99fd19724df5cfad437802c9aac15))
* **names:** read a kana name before a kinship term or a drawn-out honorific, and the spoken おねいさん ([#354](https://github.com/sokcuri/hdTrans/issues/354)) ([059c4b0](https://github.com/sokcuri/hdTrans/commit/059c4b054132b30c353b5dd3f5e93d41f54de85f))
* **names:** read a kanji name before an honorific when the honorific does not inflect its verb reading ([#364](https://github.com/sokcuri/hdTrans/issues/364)) ([3ca8ba5](https://github.com/sokcuri/hdTrans/commit/3ca8ba55721ab7496cab19946b329b69a59feafd))
* **normalize:** read kanji 様 after a predicate or の as よう ([#359](https://github.com/sokcuri/hdTrans/issues/359)) ([1d14b9f](https://github.com/sokcuri/hdTrans/commit/1d14b9fd7e286b9e3d6380a6fd5bedcf454ee9cc))
* **register:** rewrite only sentence-final predicates, and keep the levels the data showed wrong ([#333](https://github.com/sokcuri/hdTrans/issues/333)) ([908af9c](https://github.com/sokcuri/hdTrans/commit/908af9ce16fa75629722c0ae547a95f0bb3eb266))
* **register:** write a んです end after a 해요체 statement of the same quote in 해요체 ([#353](https://github.com/sokcuri/hdTrans/issues/353)) ([37814aa](https://github.com/sokcuri/hdTrans/commit/37814aa7a9402f781dab3837035a3d0812d1fc88))
* **rules:** read a name and くん before じゃない, not a rebuke ([#346](https://github.com/sokcuri/hdTrans/issues/346)) ([44e8176](https://github.com/sokcuri/hdTrans/commit/44e817601033b2ad31d30b181cbeed4a4bb80a7d))
* **rules:** read fixed constructions and set phrases from the chain ([#334](https://github.com/sokcuri/hdTrans/issues/334)) ([1c6b390](https://github.com/sokcuri/hdTrans/commit/1c6b390f69f8509f36d9333f59e12504d20d9bc9))
* **rules:** read quote constructions in と, って, とか and なんて from the chain ([#329](https://github.com/sokcuri/hdTrans/issues/329)) ([8d232f3](https://github.com/sokcuri/hdTrans/commit/8d232f3335c7e3bc3c8ecbbcaccde8bc6b09f67c))
* **rules:** read the function of sentence-final negatives ([#326](https://github.com/sokcuri/hdTrans/issues/326)) ([27c257e](https://github.com/sokcuri/hdTrans/commit/27c257eacf77452ac2ad7f454b0b2873459672dc))
* **rules:** read など, なんか, なんて after a noun before a negative as 따위 or 같은 건 ([#318](https://github.com/sokcuri/hdTrans/issues/318)) ([061740c](https://github.com/sokcuri/hdTrans/commit/061740c557d81a081ac5266329dadf87e9ce5b81))
* **segment:** read a kanji noun spelled out across a space after a lone kanji ([#372](https://github.com/sokcuri/hdTrans/issues/372)) ([c6e096a](https://github.com/sokcuri/hdTrans/commit/c6e096a038f5449fd222bd76b9a3960b99301987))
* **sound:** stutters separated by periods, kana しょうち read like 承知 ([#314](https://github.com/sokcuri/hdTrans/issues/314)) ([14fe19d](https://github.com/sokcuri/hdTrans/commit/14fe19d9208ed106237dfb0b0ec19f69cd5863a8))
* **speech:** ask plain and wh questions of dialogue by sentence type ([#348](https://github.com/sokcuri/hdTrans/issues/348)) ([a8cc8eb](https://github.com/sokcuri/hdTrans/commit/a8cc8eb4a05ce6c711f752e4fd7285c1d38d7461))
* **word:** katakana compounds — count kana no word covers as a stray piece; ウィーク 위크 ([#375](https://github.com/sokcuri/hdTrans/issues/375)) ([aba25a6](https://github.com/sokcuri/hdTrans/commit/aba25a616a0ec3f0d87fa84cad5d7ec548dc9b65))
* **word:** katakana loanword compounds — no stray name piece, -ckle and -pple endings ([#355](https://github.com/sokcuri/hdTrans/issues/355)) ([06c12e0](https://github.com/sokcuri/hdTrans/commit/06c12e03f81ea080af4d76112ec368b956cdef48))
* **word:** read godan e-row forms before 、 and kana みな as 皆 ([#349](https://github.com/sokcuri/hdTrans/issues/349)) ([e0ddb72](https://github.com/sokcuri/hdTrans/commit/e0ddb72f668ea8f722b04ea54448278216d1bffa))
* **words:** choose senses by the word, ending or mark next to them ([#319](https://github.com/sokcuri/hdTrans/issues/319)) ([e005b88](https://github.com/sokcuri/hdTrans/commit/e005b88c5b560e618367b8f596884cfec2a8fa2d))


### Performance Improvements

* index colloc patterns and skip construction families by shared atoms ([#366](https://github.com/sokcuri/hdTrans/issues/366)) ([0b74c49](https://github.com/sokcuri/hdTrans/commit/0b74c49ad88a08808f795687d2fd231cccfdf1c3))
* **register:** speech-level stage within 1.2× time and +20% memory of keep ([#335](https://github.com/sokcuri/hdTrans/issues/335)) ([10cc34a](https://github.com/sokcuri/hdTrans/commit/10cc34a8432b9f60e238bfb01fbb9bf977a407ef))

## [0.7.6](https://github.com/sokcuri/hdTrans/compare/v0.7.5...v0.7.6) (2026-10-31)


### Bug Fixes

* **analysis:** read a kanji verb continuative before the copula as its noun (311) ([2abcc3a](https://github.com/sokcuri/hdTrans/commit/2abcc3a12db2c0135409020a1266cdffb32b86ce))
* **release:** read 晴れ and other kanji continuatives before the copula as nouns ([85fc186](https://github.com/sokcuri/hdTrans/commit/85fc18690f8ff5031e2c2fbf030c3a7c3ccd1cdc))

## [0.7.5](https://github.com/sokcuri/hdTrans/compare/v0.7.4...v0.7.5) (2026-10-31)


### Bug Fixes

* **dict:** read broadcast terms, word senses and spoken phrasing of captions ([#304](https://github.com/sokcuri/hdTrans/issues/304)) ([e3894ea](https://github.com/sokcuri/hdTrans/commit/e3894eafe6eb3dc1e527bb2e81374562b16b2d9d))
* **dict:** read idioms, archaic and spoken endings, and context senses in fiction prose ([#306](https://github.com/sokcuri/hdTrans/issues/306)) ([8c0de6a](https://github.com/sokcuri/hdTrans/commit/8c0de6a2ae02654d29ce557e6a83b8de64d58af1))
* **dict:** read nouns and verbs of fiction prose by their Korean words ([#305](https://github.com/sokcuri/hdTrans/issues/305)) ([cadea27](https://github.com/sokcuri/hdTrans/commit/cadea271d48dc3ba7478774a3b9016a6b6c7a9ea))
* **names:** keep common words from becoming document-wide names ([#307](https://github.com/sokcuri/hdTrans/issues/307)) ([6570437](https://github.com/sokcuri/hdTrans/commit/65704374ad74ad8f9afbf17b4efe162c63c005fe))
* **names:** read person names, readings and honorifics consistently ([#302](https://github.com/sokcuri/hdTrans/issues/302)) ([4d59ff9](https://github.com/sokcuri/hdTrans/commit/4d59ff92b92c5d0b7b78f766cd503821eb554c8b))
* read spoken forms, Korean spelling and sound words at their cause ([#308](https://github.com/sokcuri/hdTrans/issues/308)) ([654e762](https://github.com/sokcuri/hdTrans/commit/654e7629a87b512b55d5f39c04e5df3ea384e9be))
* **release:** read fiction and caption text better and keep common words out of names ([a9d2139](https://github.com/sokcuri/hdTrans/commit/a9d21391b040b382e56c53cee989731cf4858eb2))

## [0.7.4](https://github.com/sokcuri/hdTrans/compare/v0.7.3...v0.7.4) (2026-10-29)


### Features

* **web:** two translation cards with output modes, a settings layer and per-card expand ([#283](https://github.com/sokcuri/hdTrans/issues/283)) ([9e01d40](https://github.com/sokcuri/hdTrans/commit/9e01d404575ed6b327455990fcf1cfb0c5113457))


### Bug Fixes

* **dict:** keep work titles off ordinary phrases and conjugate でございます ([#288](https://github.com/sokcuri/hdTrans/issues/288)) ([415e8d6](https://github.com/sokcuri/hdTrans/commit/415e8d654e7b0253d8a5deeaf77134335fdfb011))
* **dict:** read よろしく greetings as 잘 부탁 and regards to a person as 안부 ([#287](https://github.com/sokcuri/hdTrans/issues/287)) ([9f17712](https://github.com/sokcuri/hdTrans/commit/9f177126f1fc5df3fae1b0abcec25ad60b34275f))
* **release:** analyse spoken forms, join split words and keep source spacing ([24622c6](https://github.com/sokcuri/hdTrans/commit/24622c6bf4c11e977b873284f88e0896878a6f32))
* **sound:** keep the source spaces between sounds and copies of a word ([#284](https://github.com/sokcuri/hdTrans/issues/284)) ([e14ab67](https://github.com/sokcuri/hdTrans/commit/e14ab678c75c0d7656c06beea382e2d437820ed3))
* **sound:** write no comma the source lacks after a sound or conjunction ([#286](https://github.com/sokcuri/hdTrans/issues/286)) ([a0a0812](https://github.com/sokcuri/hdTrans/commit/a0a081210dd6503c2de345822c40c045261a68ec))
* **word:** analyse spoken and Kansai forms instead of sounding them out ([#285](https://github.com/sokcuri/hdTrans/issues/285)) ([5dcf600](https://github.com/sokcuri/hdTrans/commit/5dcf600e6da28e9eb82c259084a90c347928a9a8))
* **wrapped:** join a word split across a line break and read 半ば by its use ([#282](https://github.com/sokcuri/hdTrans/issues/282)) ([e82a7e5](https://github.com/sokcuri/hdTrans/commit/e82a7e5c0cd1d88b97df5f4797a1ad735f7bf36c))

## [0.7.3](https://github.com/sokcuri/hdTrans/compare/v0.7.2...v0.7.3) (2026-10-28)


### Bug Fixes

* **release:** space sign-led words by the word before them and keep Ehnd marks working ([2130884](https://github.com/sokcuri/hdTrans/commit/213088425802e9521afa72d20471aee818ffd92e))
* **spacing:** space sign-led words by the row before them and keep pre-filter marks out of words ([#278](https://github.com/sokcuri/hdTrans/issues/278)) ([4d32c37](https://github.com/sokcuri/hdTrans/commit/4d32c374ea4ae483c9771ff9a5738bf34906f55b))

## [0.7.2](https://github.com/sokcuri/hdTrans/compare/v0.7.1...v0.7.2) (2026-10-27)


### Features

* **tools:** find dictionary rows that shadow the words they are made of ([#260](https://github.com/sokcuri/hdTrans/issues/260)) ([0bc9123](https://github.com/sokcuri/hdTrans/commit/0bc9123ffd123d524bb1616d3cf504f6640ca05e))


### Bug Fixes

* **dict:** drop name rows that read ordinary phrases as unrelated titles ([#259](https://github.com/sokcuri/hdTrans/issues/259)) ([6cb5055](https://github.com/sokcuri/hdTrans/commit/6cb50557a9ce1218b33c54b215f4f2895eb34fd6))
* **dict:** drop name rows whose key starts with a particle ([#261](https://github.com/sokcuri/hdTrans/issues/261)) ([62727b2](https://github.com/sokcuri/hdTrans/commit/62727b286e963311985a1ac762ecca2c65ea63fd))
* **dict:** keep 쓰리 in established loanwords ([#269](https://github.com/sokcuri/hdTrans/issues/269)) ([f197f04](https://github.com/sokcuri/hdTrans/commit/f197f04d93e1d9b9a1e320a3da1a3c74c8d0057a))
* **dict:** read web-novel phrases as Korean words ([#263](https://github.com/sokcuri/hdTrans/issues/263)) ([191e33f](https://github.com/sokcuri/hdTrans/commit/191e33f2ec670eb3f00e3f72dc17a7ddac349acb))
* **dict:** read 一人暮らしの and 当てつけ as Korean words ([#265](https://github.com/sokcuri/hdTrans/issues/265)) ([a66e3fa](https://github.com/sokcuri/hdTrans/commit/a66e3fad16bdb1abb4b94f1a0bb224d63020fb03))
* **dict:** read 聖さん as a name with さん, not 성찬 ([#264](https://github.com/sokcuri/hdTrans/issues/264)) ([1a39d92](https://github.com/sokcuri/hdTrans/commit/1a39d921da2ce878dcad0e8774f3b39a48292062))
* **dict:** spell katakana loanwords by the standard and transliterate English phrases ([#262](https://github.com/sokcuri/hdTrans/issues/262)) ([4ced747](https://github.com/sokcuri/hdTrans/commit/4ced747ccec23fd5dab9f11d7252b6afeed6d3b7))
* **grammar:** read greeting どうも, ことも + できず and 両親を養う naturally ([#266](https://github.com/sokcuri/hdTrans/issues/266)) ([d371bc5](https://github.com/sokcuri/hdTrans/commit/d371bc54ab4be4ae26af4d371fd5b00edbdb3aea))
* **grammar:** read quoting などと as a quote, not a list ([#267](https://github.com/sokcuri/hdTrans/issues/267)) ([9d63d8b](https://github.com/sokcuri/hdTrans/commit/9d63d8bc56eb375542184324c5e8e3de1f1833b8))
* **release:** read name rows, loanwords and quoting などと correctly ([720f754](https://github.com/sokcuri/hdTrans/commit/720f754c73dd7253539f3ec6124b9ab2bdb2985a))

## [0.7.1](https://github.com/sokcuri/hdTrans/compare/v0.7.0...v0.7.1) (2026-10-27)


### Bug Fixes

* **dict:** read 気味悪がる, 面白がる and 可愛がられる as verbs ([#252](https://github.com/sokcuri/hdTrans/issues/252)) ([bc6c792](https://github.com/sokcuri/hdTrans/commit/bc6c7929747925dd0f34c105f2fb94cfd57f9d4d))
* **release:** read 気味悪がる, 面白がる and 可愛がられる as verbs ([d183523](https://github.com/sokcuri/hdTrans/commit/d183523c32f6b096320846f5c26696bf88e05cfe))

## [0.7.0](https://github.com/sokcuri/hdTrans/compare/v0.6.2...v0.7.0) (2026-10-27)


### ⚠ BREAKING CHANGES

* **data:** users of 0.6.2 or earlier move user/ and Ehnd dictionaries into hdtrans-data/. Expectation sets are unchanged.

### Features

* **data:** read native data from hdtrans-data next to the program ([#230](https://github.com/sokcuri/hdTrans/issues/230)) ([f3a7840](https://github.com/sokcuri/hdTrans/commit/f3a7840f65084f99135671b46c4a1de261f715f4))
* **dict:** skip bad dictionary rows and keep the old stack on failed reloads ([#226](https://github.com/sokcuri/hdTrans/issues/226)) ([35fd56c](https://github.com/sokcuri/hdTrans/commit/35fd56c0b7f26565b4b5863c3c4592fb793e1f9f))
* **gui:** add a 사전 확인 button to the log tab ([#235](https://github.com/sokcuri/hdTrans/issues/235)) ([1ddba56](https://github.com/sokcuri/hdTrans/commit/1ddba5636fc2394a56dc90a46c78cf76d61171d0))
* **gui:** log dictionary changes as full rows and pick up external edits ([#247](https://github.com/sokcuri/hdTrans/issues/247)) ([e1269c8](https://github.com/sokcuri/hdTrans/commit/e1269c8f878e4a26352b08872aad3f2009830851))
* **gui:** search the 사전 tab entries ([#249](https://github.com/sokcuri/hdTrans/issues/249)) ([187432c](https://github.com/sokcuri/hdTrans/commit/187432c0c7a418533613d281445a759913e005bb))
* **release:** hdtrans-data folder, dictionary warnings and a fuller dictionary tab ([f6c87f2](https://github.com/sokcuri/hdTrans/commit/f6c87f222e7ec175a4e1f3f44287ec77478f45be))
* **web:** credit the author in the title and put the version on its own line ([#213](https://github.com/sokcuri/hdTrans/issues/213)) ([c57d82f](https://github.com/sokcuri/hdTrans/commit/c57d82f22b9ee36f13c04c07ae5ebc70bf6bacef))


### Bug Fixes

* **conjugation:** read short causatives and the past of かねる ([#217](https://github.com/sokcuri/hdTrans/issues/217)) ([6e74d62](https://github.com/sokcuri/hdTrans/commit/6e74d620660eb64627eee2f50ac26ea5831655f7))
* **dict:** add the missing ざわつき noun ([#198](https://github.com/sokcuri/hdTrans/issues/198)) ([860fbd2](https://github.com/sokcuri/hdTrans/commit/860fbd2c6b030cf4684bb5308da4462c48d8088a))
* **dict:** add the missing 横たえる verb stem ([#191](https://github.com/sokcuri/hdTrans/issues/191)) ([4c6b441](https://github.com/sokcuri/hdTrans/commit/4c6b441bc91d1dc42924453c0dfc1c6133810939))
* **dict:** give 32 rows marker families that fit their class ([#227](https://github.com/sokcuri/hdTrans/issues/227)) ([a39b124](https://github.com/sokcuri/hdTrans/commit/a39b124a888eb40d4fc12e39f52b81984abd9b90))
* **dict:** keep work-title rows from matching ordinary phrases ([#219](https://github.com/sokcuri/hdTrans/issues/219)) ([2e11737](https://github.com/sokcuri/hdTrans/commit/2e11737277a9a7108f6a8772f0d3a4a1bc33ca78))
* **dict:** mark 連綿 as a tari noun ([#199](https://github.com/sokcuri/hdTrans/issues/199)) ([a50be6c](https://github.com/sokcuri/hdTrans/commit/a50be6c64965cdc73309a1955f562cc4e09ec235))
* **dict:** read common idioms as the Korean idioms and 苦手 of things as 질색 ([#237](https://github.com/sokcuri/hdTrans/issues/237)) ([f58fb68](https://github.com/sokcuri/hdTrans/commit/f58fb6838907ea4e6a11f99a09e3342c80fce53e))
* **dict:** read 月光花 as 월광화 and keep two coined titles ([#220](https://github.com/sokcuri/hdTrans/issues/220)) ([c5a3bb5](https://github.com/sokcuri/hdTrans/commit/c5a3bb5a7587de251508d3d0cfc6dc79a420944b))
* **dict:** read 迷惑だ as 민폐다, 迷惑する as 곤란해하다 and a past before laughter as ended ([#250](https://github.com/sokcuri/hdTrans/issues/250)) ([09f2c1b](https://github.com/sokcuri/hdTrans/commit/09f2c1bd6cbdbdc7f083a9a74c63cc0757217b6a))
* **dict:** regenerate the rules program and fix two targets after the bulk merge ([0ce2ad2](https://github.com/sokcuri/hdTrans/commit/0ce2ad22facccd9e2ef237c8418f2dbe54892542))
* **dict:** render coined work titles literally and keep their symbols ([#221](https://github.com/sokcuri/hdTrans/issues/221)) ([3f2250e](https://github.com/sokcuri/hdTrans/commit/3f2250ed0bc548f1b2c079ac5a2be475b5c0acfb))
* **dict:** render work titles literally instead of unrelated release titles ([#239](https://github.com/sokcuri/hdTrans/issues/239)) ([8b8884d](https://github.com/sokcuri/hdTrans/commit/8b8884d530eec07472885688f4cb839969b69df1))
* **dict:** tell literal 油を売る, read が苦手 of food and noun に越したことはない ([#244](https://github.com/sokcuri/hdTrans/issues/244)) ([5b94787](https://github.com/sokcuri/hdTrans/commit/5b94787941c38d68ea3685982edd2d419851120c))
* **dict:** type 瞼 as an eyelid body part ([#197](https://github.com/sokcuri/hdTrans/issues/197)) ([a8c5c88](https://github.com/sokcuri/hdTrans/commit/a8c5c8879a64ae1050d1ea5298f4683a7a2be196))
* **dict:** write Korean in 87 targets that held kana or kanji ([#228](https://github.com/sokcuri/hdTrans/issues/228)) ([76713da](https://github.com/sokcuri/hdTrans/commit/76713daa4a8e462cc950056cde81ee4fc0fe8208))
* **grammar:** distinguish synthetic causative potential from passive ([#208](https://github.com/sokcuri/hdTrans/issues/208)) ([fdebfae](https://github.com/sokcuri/hdTrans/commit/fdebfae999f9210258dca5c509e0afb57a023091))
* **grammar:** exclude plain passive volition from presumptive selection ([#222](https://github.com/sokcuri/hdTrans/issues/222)) ([514905b](https://github.com/sokcuri/hdTrans/commit/514905b0fc09515e3034639e16964e5a431a00e3))
* **grammar:** preserve lexical causative-passive polite statements ([#216](https://github.com/sokcuri/hdTrans/issues/216)) ([afafeb3](https://github.com/sokcuri/hdTrans/commit/afafeb3b3f756cbfba38f828802ce87feca2d702))
* **grammar:** read a derived causative in られよう as the causative-passive ([#234](https://github.com/sokcuri/hdTrans/issues/234)) ([b8d59ec](https://github.com/sokcuri/hdTrans/commit/b8d59ec460b0cfdaf59156a8f35d0a92b07c39e8))
* **grammar:** read させてもらう as the speaker's act with leave ([#218](https://github.com/sokcuri/hdTrans/issues/218)) ([2b9bb6f](https://github.com/sokcuri/hdTrans/commit/2b9bb6f5592d0d9cb9f84901942bdd48bbb8c685))
* **gui:** clear the entry fields after adding a dictionary row ([#243](https://github.com/sokcuri/hdTrans/issues/243)) ([7724bfb](https://github.com/sokcuri/hdTrans/commit/7724bfb168fd1b347499be61808cbfcffe07f497))
* **layout:** preserve spaced fillers and bound grammar ([#201](https://github.com/sokcuri/hdTrans/issues/201)) ([8283606](https://github.com/sokcuri/hdTrans/commit/8283606b860fa78c3ec51c1f4049c628c091b831))
* **lookup:** read a prefix kanji before a common word instead of a place name ([#224](https://github.com/sokcuri/hdTrans/issues/224)) ([8becc8e](https://github.com/sokcuri/hdTrans/commit/8becc8e6372c0d40e0869ac3225317e29d05dbfa))
* **markup:** read &lt;R&gt; ruby tags like brace ruby and keep text brackets ([#242](https://github.com/sokcuri/hdTrans/issues/242)) ([5c4b005](https://github.com/sokcuri/hdTrans/commit/5c4b0056c64f54484be451068666c46e76e19ae7))
* **names:** honor explicit readings in speaker labels ([#206](https://github.com/sokcuri/hdTrans/issues/206)) ([2a4201e](https://github.com/sokcuri/hdTrans/commit/2a4201ef9baa0e35acebdcc898599c53cdcc3a21))
* **names:** keep compounds of common katakana words out of document names ([#211](https://github.com/sokcuri/hdTrans/issues/211)) ([0426a8a](https://github.com/sokcuri/hdTrans/commit/0426a8ad438e828160be3fc001fe688a20211fc2))
* **names:** read marked lone name kanji like the bare line, and read unread kana ([#245](https://github.com/sokcuri/hdTrans/issues/245)) ([d622eba](https://github.com/sokcuri/hdTrans/commit/d622eba5d1fda0b9c0d47a400574d6cddda755a6))
* **names:** read work titles with the marks and kana of the text ([#225](https://github.com/sokcuri/hdTrans/issues/225)) ([41eeea6](https://github.com/sokcuri/hdTrans/commit/41eeea62a94ab4a91d22bfbeac11b9eda79f7f0d))
* **normalize:** compose canonical kana before ruby parsing ([#209](https://github.com/sokcuri/hdTrans/issues/209)) ([aae477f](https://github.com/sokcuri/hdTrans/commit/aae477f7f5ab63908ba3b2ca4cd93886d8ed976a))
* **normalize:** compose kana before name and reading discovery ([#212](https://github.com/sokcuri/hdTrans/issues/212)) ([988faa6](https://github.com/sokcuri/hdTrans/commit/988faa6328b112ad802bcacbe120a5b089ef59ca))
* **output:** end 아니다 in 아니야 and 아니에요 for every family, also before laughter ([#246](https://github.com/sokcuri/hdTrans/issues/246)) ([6c5fdb8](https://github.com/sokcuri/hdTrans/commit/6c5fdb8f82fd9c6fb36fda97e3d28a33d9075f26))
* **output:** never emit raw conjugation markers ([#229](https://github.com/sokcuri/hdTrans/issues/229)) ([6b7e6cf](https://github.com/sokcuri/hdTrans/commit/6b7e6cf9494a251a25f57d3814fd320a24b1506b))
* **release:** date new release entries in Asia/Seoul ([#215](https://github.com/sokcuri/hdTrans/issues/215)) ([0817e60](https://github.com/sokcuri/hdTrans/commit/0817e60f4c0ea1c6e1240db1358ed1d19b0f560b))
* **rewrite:** end spoken lines in 해체 and read quoted ちゃう by what befalls one ([#241](https://github.com/sokcuri/hdTrans/issues/241)) ([dec707e](https://github.com/sokcuri/hdTrans/commit/dec707e447e9957b5cb2db835d30043c1d7ee49a))
* **rewrite:** read Xとしている of a 하다 adjective as that adjective ([#233](https://github.com/sokcuri/hdTrans/issues/233)) ([b74b2e1](https://github.com/sokcuri/hdTrans/commit/b74b2e1935720e6dc44ed2e0cf81508740a0d494))
* **rewrite:** read しんとしている as 고요하다 ([#248](https://github.com/sokcuri/hdTrans/issues/248)) ([b14a399](https://github.com/sokcuri/hdTrans/commit/b14a399e56e31926c916967f0bb601259e3965b5))
* **rules:** normalize terminal negative imperatives ([#203](https://github.com/sokcuri/hdTrans/issues/203)) ([d2109d2](https://github.com/sokcuri/hdTrans/commit/d2109d2cae0d089bb15da353f53c824c00079ed1))
* **rules:** read marks, ＄ and stretched kana after the symbol fix ([#238](https://github.com/sokcuri/hdTrans/issues/238)) ([e63062c](https://github.com/sokcuri/hdTrans/commit/e63062c22c2069ee627b09f6be424ca073fecc13))
* **spacing:** read unit signs by their reading and space numbers written with signs ([#236](https://github.com/sokcuri/hdTrans/issues/236)) ([3116d30](https://github.com/sokcuri/hdTrans/commit/3116d307637f396ece9023c501c4a6b0f70a1ce9))
* **spacing:** space a Latin word from the Korean noun after it ([#223](https://github.com/sokcuri/hdTrans/issues/223)) ([c72f584](https://github.com/sokcuri/hdTrans/commit/c72f58438bc6b1a98a835973165fb56894894ac9))
* **speech:** distinguish おいで requests from respectful progressives ([#200](https://github.com/sokcuri/hdTrans/issues/200)) ([0a6fccf](https://github.com/sokcuri/hdTrans/commit/0a6fccff30d5e279150f6581fcea0a84f8b5e883))
* **text:** keep Chinese text as written and read every Japanese kanji ([#240](https://github.com/sokcuri/hdTrans/issues/240)) ([b7ad335](https://github.com/sokcuri/hdTrans/commit/b7ad33516ba42af137dd403d985d7554033bc593))
* **tokenizer:** preserve Latin identifiers after kana ([#210](https://github.com/sokcuri/hdTrans/issues/210)) ([138235c](https://github.com/sokcuri/hdTrans/commit/138235cc059b4bc12afa886a49cfd8714f44b9cb))
* **tokenizer:** write symbols as they stand and read 〇, 々, ゝ, ～ by context ([#231](https://github.com/sokcuri/hdTrans/issues/231)) ([816a1a0](https://github.com/sokcuri/hdTrans/commit/816a1a00ffaaf04f2455cb7b550c42aa9083ce93))
* **word:** keep degree-suffix negation out of adnominal parsing ([#207](https://github.com/sokcuri/hdTrans/issues/207)) ([12c0c32](https://github.com/sokcuri/hdTrans/commit/12c0c328d98f2d1f4f568b376e0ee15d0b00c7dc))
* **word:** preserve unknown kana stems before particles and endings ([#202](https://github.com/sokcuri/hdTrans/issues/202)) ([80eb903](https://github.com/sokcuri/hdTrans/commit/80eb9032182355dc315699fc0c50adfaf31381f4))
* **word:** read だけ before a verb as the particle ([#232](https://github.com/sokcuri/hdTrans/issues/232)) ([d0c1ded](https://github.com/sokcuri/hdTrans/commit/d0c1ded94e7eb98a46613312bef5f843eb30dc49))

## [0.6.2](https://github.com/sokcuri/hdTrans/compare/v0.6.1...v0.6.2) (2026-10-26)


### Bug Fixes

* **dict:** keep compound event and dish nouns together ([#188](https://github.com/sokcuri/hdTrans/issues/188)) ([b7b9984](https://github.com/sokcuri/hdTrans/commit/b7b9984ad35bb8d69289e59404216170c890e015))
* **dict:** read 真逆 as the noun 정반대 ([#189](https://github.com/sokcuri/hdTrans/issues/189)) ([7871883](https://github.com/sokcuri/hdTrans/commit/7871883b4e5cb0eca5e7bb1bf71a391fa25be8f4))
* **dict:** restore predicate markers and action noun glosses ([#190](https://github.com/sokcuri/hdTrans/issues/190)) ([f1eeacc](https://github.com/sokcuri/hdTrans/commit/f1eeacce964d3241eccc3299e8289d2569a04f92))
* **names:** read caption speaker labels as names and start the speech after them ([#183](https://github.com/sokcuri/hdTrans/issues/183)) ([d6dd31e](https://github.com/sokcuri/hdTrans/commit/d6dd31e95d8ec9554c57bc4deba49bca87bc1530))
* read spoken contractions and causative passives in captions ([#185](https://github.com/sokcuri/hdTrans/issues/185)) ([967cac1](https://github.com/sokcuri/hdTrans/commit/967cac197f42dff4f01839af8a5a266aff8f438c))
* **release:** read TV captions, spoken contractions and caption names better ([94a178a](https://github.com/sokcuri/hdTrans/commit/94a178a57988be9a4752438d4e4dbf04f71b6352))
* **segment:** read a number in round brackets at a line start as an item number ([#193](https://github.com/sokcuri/hdTrans/issues/193)) ([30eff5a](https://github.com/sokcuri/hdTrans/commit/30eff5a318a5d3c34cd0cb2ef7dc51e79992de79))
* **sound:** read fused and clipped adjective endings as the adjective ([#192](https://github.com/sokcuri/hdTrans/issues/192)) ([8da4892](https://github.com/sokcuri/hdTrans/commit/8da4892f30dc8d156b7eb19bf75519fb5e3ded65))
* **tokenizer:** read a space between Japanese words as a word boundary ([#184](https://github.com/sokcuri/hdTrans/issues/184)) ([8e4466a](https://github.com/sokcuri/hdTrans/commit/8e4466a78eb81c351f7043dcd4bb27e56ff3e4e1))
* **wrapped:** join a bare predicate with the noun it describes on the next line ([#187](https://github.com/sokcuri/hdTrans/issues/187)) ([0602f09](https://github.com/sokcuri/hdTrans/commit/0602f097da89719de07a19c873716c8fb471de8f))


### Performance Improvements

* skip dictionary lookups that cannot match, and keep 言っとくけど ([#194](https://github.com/sokcuri/hdTrans/issues/194)) ([d203112](https://github.com/sokcuri/hdTrans/commit/d2031122b8306f982b084fabd8f0844fc3d52aee))

## [0.6.1](https://github.com/sokcuri/hdTrans/compare/v0.6.0...v0.6.1) (2026-10-26)


### Features

* join lines broken mid-sentence when asked ([#179](https://github.com/sokcuri/hdTrans/issues/179)) ([2fdb13f](https://github.com/sokcuri/hdTrans/commit/2fdb13f43d541bf6290a92fa429e068d93f5a9a6))


### Bug Fixes

* **release:** translate lines broken mid-sentence and take earlier lines as context ([2f792e7](https://github.com/sokcuri/hdTrans/commit/2f792e70b64604160273cc943bdea119233e9627))

## [0.6.0](https://github.com/sokcuri/hdTrans/compare/v0.5.9...v0.6.0) (2026-10-26)


### Features

* **release:** license hdTrans under MPL-2.0 and add a security policy ([ae21362](https://github.com/sokcuri/hdTrans/commit/ae21362a7081b2ebbc18228293112639c7d8aff4))

## [0.5.9](https://github.com/sokcuri/hdTrans/compare/v0.5.8...v0.5.9) (2026-10-26)


### Features

* **gui:** merge the windows into tabs and add a dictionary tab ([#170](https://github.com/sokcuri/hdTrans/issues/170)) ([2ad8e7c](https://github.com/sokcuri/hdTrans/commit/2ad8e7ce5c7e96efda1dc8eaefc8b8977f2b09b0))
* **gui:** take dropped files in the main and document windows ([#168](https://github.com/sokcuri/hdTrans/issues/168)) ([640792d](https://github.com/sokcuri/hdTrans/commit/640792de02e6c3524907223d81210df29a04d07d)), refs [#165](https://github.com/sokcuri/hdTrans/issues/165)
* **gui:** translate several documents into the source or a chosen folder ([#166](https://github.com/sokcuri/hdTrans/issues/166)) ([d324609](https://github.com/sokcuri/hdTrans/commit/d324609b50a20e41d6f870299e42eddff2c4d31e)), refs [#165](https://github.com/sokcuri/hdTrans/issues/165)
* **web:** add a dictionary tab with several user dictionaries ([#169](https://github.com/sokcuri/hdTrans/issues/169)) ([fa190f8](https://github.com/sokcuri/hdTrans/commit/fa190f871dbfb56096d5b2b2cd53db3f09f833c7))
* **web:** add a document tab that translates several text files ([#167](https://github.com/sokcuri/hdTrans/issues/167)) ([e4e2cda](https://github.com/sokcuri/hdTrans/commit/e4e2cda015117646a0323ef870fb6c37c26498f9))


### Bug Fixes

* **gui:** keep the window and the translate row inside the screen ([#171](https://github.com/sokcuri/hdTrans/issues/171)) ([f6ae136](https://github.com/sokcuri/hdTrans/commit/f6ae136dc8dc89d54b31122c0e7ca3bdd2f5eed7))
* keep the source's line endings in translated documents ([#173](https://github.com/sokcuri/hdTrans/issues/173)) ([7b61b86](https://github.com/sokcuri/hdTrans/commit/7b61b86b5037edea96f0807068622ef3247f6549))
* **release:** translate documents and manage user dictionaries on the web and in the Windows app ([870abec](https://github.com/sokcuri/hdTrans/commit/870abec7df42025be52a44fa7ba292aebbef04c9))

## [0.5.8](https://github.com/sokcuri/hdTrans/compare/v0.5.7...v0.5.8) (2026-10-25)


### Bug Fixes

* **release:** make snapshot lookups as fast as loaded dictionaries ([7a11b8f](https://github.com/sokcuri/hdTrans/commit/7a11b8f3eb3fce060cd59783e891f24aaa3e8a78))


### Performance Improvements

* **dict:** check the record bytes of a key group once per lookup ([#163](https://github.com/sokcuri/hdTrans/issues/163)) ([8a7fdbf](https://github.com/sokcuri/hdTrans/commit/8a7fdbf1575c5cfe30a12b1538f83276b968326e))

## [0.5.7](https://github.com/sokcuri/hdTrans/compare/v0.5.6...v0.5.7) (2026-10-25)


### Features

* **speech:** read bare lines of speech in soft as quoted speech ([#160](https://github.com/sokcuri/hdTrans/issues/160)) ([095ae97](https://github.com/sokcuri/hdTrans/commit/095ae97a76d1b92cb2169b47b72c7e6d3319789d))


### Bug Fixes

* **release:** let soft speech cover bracketless dialogue and explain speech and translation modes ([6889a47](https://github.com/sokcuri/hdTrans/commit/6889a47aa3e64e49dddbc7f48085978b314a4170))

## [0.5.6](https://github.com/sokcuri/hdTrans/compare/v0.5.5...v0.5.6) (2026-10-25)


### Bug Fixes

* **release:** cut hot-path work and let soft speech cover bracketless dialogue ([0d14f69](https://github.com/sokcuri/hdTrans/commit/0d14f69834f92a88fe7932845c1ffe475cabb07b))


### Performance Improvements

* cut about 6% of instructions from hot paths with no change in output ([#159](https://github.com/sokcuri/hdTrans/issues/159)) ([2b56a9c](https://github.com/sokcuri/hdTrans/commit/2b56a9ccc4860341a0667c2746c96c4e93f957a4))

## [0.5.5](https://github.com/sokcuri/hdTrans/compare/v0.5.4...v0.5.5) (2026-10-25)


### Bug Fixes

* **dict:** read set phrases of dialogue tone by their use ([#157](https://github.com/sokcuri/hdTrans/issues/157)) ([ed3d893](https://github.com/sokcuri/hdTrans/commit/ed3d8938262558565809fb79336cdcc935453da0))
* **engine:** keep nothing from one translate call to the next ([#156](https://github.com/sokcuri/hdTrans/issues/156)) ([c4e4ea7](https://github.com/sokcuri/hdTrans/commit/c4e4ea73c04dbe3f0581f584c618e5c4f3907cdf))
* **release:** keep translate calls independent and read common dialogue phrases naturally ([b0a3dcb](https://github.com/sokcuri/hdTrans/commit/b0a3dcb29056c73a4d95f75ba77b6e053aab21a4))

## [0.5.4](https://github.com/sokcuri/hdTrans/compare/v0.5.3...v0.5.4) (2026-10-25)


### Bug Fixes

* **dict:** read 第一子, 第一歩 and 第一声 as 첫째 아이, 첫걸음 and 첫마디 ([#153](https://github.com/sokcuri/hdTrans/issues/153)) ([b62f24f](https://github.com/sokcuri/hdTrans/commit/b62f24f9ff849f3dd8766dd511867e73d5800a73))
* **grammar:** read particles, endings and quotes of the web-example review classes ([#152](https://github.com/sokcuri/hdTrans/issues/152)) ([d853a81](https://github.com/sokcuri/hdTrans/commit/d853a81f8ba7059d0b9e40a0c99a3836b50aa862))
* **grammar:** read ほしい after a て form as -아 줬으면 좋겠다 ([#154](https://github.com/sokcuri/hdTrans/issues/154)) ([d948478](https://github.com/sokcuri/hdTrans/commit/d9484784702214f1174dfe779361a45b791d66b6))
* **release:** read function nouns, discourse words and particles by use and stop the merge conflicts of generated files ([6f63e90](https://github.com/sokcuri/hdTrans/commit/6f63e9016de7b811e1dce8b72cd2883963b6d7b1))
* **translation:** read function nouns, discourse words, names and the ぽい tic by use ([#151](https://github.com/sokcuri/hdTrans/issues/151)) ([d389075](https://github.com/sokcuri/hdTrans/commit/d389075db2181351850c1ac79a870a37f3ae8139))

## [0.5.3](https://github.com/sokcuri/hdTrans/compare/v0.5.2...v0.5.3) (2026-10-25)


### Features

* **speech:** speak plain ends before marks, ask politely before ？, read lone やった as 앗싸 and お兄ちゃん as 오빠 ([#138](https://github.com/sokcuri/hdTrans/issues/138)) ([49c4885](https://github.com/sokcuri/hdTrans/commit/49c4885d35d9f4c81899f1ab94f5a96d659969ae))


### Bug Fixes

* **dict:** dialogue senses, missing naval compounds and 하기 nouns before する ([#118](https://github.com/sokcuri/hdTrans/issues/118)) ([4c62425](https://github.com/sokcuri/hdTrans/commit/4c62425284fe1e89d3bd9abd19f9f22be1265481))
* **grammar:** read retorts after a pause, lone なきゃ, から and し after a finished predicate, and かと思った ([#136](https://github.com/sokcuri/hdTrans/issues/136)) ([93fba6d](https://github.com/sokcuri/hdTrans/commit/93fba6dd341a92be8d1ed2cec8a2cc3d062fb196))
* **layout:** close brackets without a space, read typed escapes as boundaries and fold old kanji forms ([#116](https://github.com/sokcuri/hdTrans/issues/116)) ([e1b91c7](https://github.com/sokcuri/hdTrans/commit/e1b91c75b833ddb5c815eb54a65698a38757df08))
* **names:** read names that a cue in the line or document names, and ちゃん as 짱 ([#126](https://github.com/sokcuri/hdTrans/issues/126)) ([5831ca5](https://github.com/sokcuri/hdTrans/commit/5831ca5f0464fad36a8947a178746988d438a1e1))
* **particles:** read って, でも, とは, より, で, ごと, それに and なんで by the words around them ([#121](https://github.com/sokcuri/hdTrans/issues/121)) ([ef6e1a3](https://github.com/sokcuri/hdTrans/commit/ef6e1a3503d4b802532484682430c877330cdd5e))
* release review clean-ups for 0.5.3 ([#143](https://github.com/sokcuri/hdTrans/issues/143)) ([2191b80](https://github.com/sokcuri/hdTrans/commit/2191b80c09ba89fe63562d447a0e3fb53eda8217))
* **release:** read names by their cues, particles by their neighbours and spoken ends by their marks ([89bf344](https://github.com/sokcuri/hdTrans/commit/89bf34466d69bfb741e22c55ad570c77bd1db40a))
* **sound:** decide a drawn run inside a word once for every sound start before it ([#141](https://github.com/sokcuri/hdTrans/issues/141)) ([62366f2](https://github.com/sokcuri/hdTrans/commit/62366f24bfca84c54a4db9b2b4515fd789b99209))
* **sound:** read emphasized, stretched and spaced-out input as its words ([#115](https://github.com/sokcuri/hdTrans/issues/115)) ([be7fc38](https://github.com/sokcuri/hdTrans/commit/be7fc38bd66a1e24449b76dde322f3e79fcf870d))
* **translation:** keep the kana the analysis cannot place, and ratchet the inputs that keep them ([#122](https://github.com/sokcuri/hdTrans/issues/122)) ([3309283](https://github.com/sokcuri/hdTrans/commit/3309283211d644cb29fe8d2d6c60fa73c2d0dab7))
* **translation:** read ー inside hiragana words through one drawn-word decision, じゃねえ, lone そ and drawn ちゃーん tags ([#133](https://github.com/sokcuri/hdTrans/issues/133)) ([989e97f](https://github.com/sokcuri/hdTrans/commit/989e97fc7a329fa20677fe1631ad6240612531d9))
* **translation:** read acceptable いい, rhetorical ではないか and the adnominal before の, and conjugate old and polite sentence ends ([#123](https://github.com/sokcuri/hdTrans/issues/123)) ([dfd23c2](https://github.com/sokcuri/hdTrans/commit/dfd23c288c0036a3cd7a4f6618922e1514255c82))
* **translation:** read drawn cry adjectives, のよ questions, 申せ, 好き runs and drawn 様 by use ([#130](https://github.com/sokcuri/hdTrans/issues/130)) ([c810b19](https://github.com/sokcuri/hdTrans/commit/c810b199af68a90618324c829add0c06e6a3c6b3))
* **translation:** read giving volitionals as 주마, the benefactive potential もらえ as 주다 and stored 出す as 꺼내다 ([#139](https://github.com/sokcuri/hdTrans/issues/139)) ([d1eb6c3](https://github.com/sokcuri/hdTrans/commit/d1eb6c346d28e09def8836b64df447c170ebfd7b))
* **translation:** read greetings, causative せ, predicates before a copula, であります and hiragana name calls by use ([#135](https://github.com/sokcuri/hdTrans/issues/135)) ([d70dbd5](https://github.com/sokcuri/hdTrans/commit/d70dbd5ecadbf438daabe8cf30393690551eead3))
* **translation:** read potential negations, verb forms said with ん, っ or と, and the よかった of relief ([#120](https://github.com/sokcuri/hdTrans/issues/120)) ([0dc0c80](https://github.com/sokcuri/hdTrans/commit/0dc0c80fca0d7acdb8d9b332fd0762faa00c4cb2))
* **translation:** read the speaker's offers, humble acts, sorties, orders and short answers in dialogue ([#124](https://github.com/sokcuri/hdTrans/issues/124)) ([9321cc9](https://github.com/sokcuri/hdTrans/commit/9321cc9133404a96529fda7099cb5183dd25fd1a))
* **translation:** read unit numbers, 第一 ordinals, ている result states, the Kansai ちゃう and いい感じ by use ([#132](https://github.com/sokcuri/hdTrans/issues/132)) ([eb3e2dd](https://github.com/sokcuri/hdTrans/commit/eb3e2dd43e32ed0199099bd2836c69835fcc6757))
* **translation:** read かける aspect, 助かる, lone 違う and kana homographs in dialogue ([#137](https://github.com/sokcuri/hdTrans/issues/137)) ([fd87014](https://github.com/sokcuri/hdTrans/commit/fd870143639a9c1900bbe5b7f2fcc493b64efd41))

## [0.5.2](https://github.com/sokcuri/hdTrans/compare/v0.5.1...v0.5.2) (2026-10-24)


### Bug Fixes

* follow-ups to the drops fixes (name suffixes, a repeated row, spec rows, CI drops budget) ([#108](https://github.com/sokcuri/hdTrans/issues/108)) ([ce59bef](https://github.com/sokcuri/hdTrans/commit/ce59bef980cbf00c2fb5f8be70efece2945454dd))
* release review clean-ups for 0.5.2 ([#128](https://github.com/sokcuri/hdTrans/issues/128)) ([a6ed2d0](https://github.com/sokcuri/hdTrans/commit/a6ed2d02ef1f5f2daa194fde553163819f7fea19))
* **build:** report dev for builds that are not on a release tag ([#111](https://github.com/sokcuri/hdTrans/issues/111)) ([96122d2](https://github.com/sokcuri/hdTrans/commit/96122d2f6a4dc16d9464dd8698096c8302d5872e))
* **contracted:** read the dropped kana of いる, あげる and やる as the full form ([#117](https://github.com/sokcuri/hdTrans/issues/117)) ([d33a3b3](https://github.com/sokcuri/hdTrans/commit/d33a3b32493baa13530e9b2c250028d7cf046858))
* **normalize:** read a run of っ inside a word as one っ ([#107](https://github.com/sokcuri/hdTrans/issues/107)) ([06e7162](https://github.com/sokcuri/hdTrans/commit/06e7162790fb8b3d5b5d4f3e8a19a252fcab10e3))
* **release:** keep meanings from flipping, decide (ら)れ once and read stretched spellings and laughter as words ([#129](https://github.com/sokcuri/hdTrans/issues/129)) ([cc37a84](https://github.com/sokcuri/hdTrans/commit/cc37a84e86fcfefc7ffbd41e3f4b1451b39b1580))
* **sound:** close every clipped copy of a repeated cry with ㅅ and read 痛っ as 아얏 ([#112](https://github.com/sokcuri/hdTrans/issues/112)) ([20e5c0a](https://github.com/sokcuri/hdTrans/commit/20e5c0af0f1cde62e9c3e946ab0c9a294140d618))
* **sound:** decide laughing w from the source and join it to laughter words ([#110](https://github.com/sokcuri/hdTrans/issues/110)) ([34165f6](https://github.com/sokcuri/hdTrans/commit/34165f687b3f96359f1e3d357e639ffd7197b16f))
* **sound:** read drawn ちゃーん, くーん and たーんと in sound words, verb forms and the adverb correctly ([#106](https://github.com/sokcuri/hdTrans/issues/106)) ([1cffeb5](https://github.com/sokcuri/hdTrans/commit/1cffeb5e03c77d78a817172f364aec457b236e14))
* **translation:** add a critical meaning-flip suite and fix と思うな, 行ってきた and に before potentials ([#99](https://github.com/sokcuri/hdTrans/issues/99)) ([a223173](https://github.com/sokcuri/hdTrans/commit/a2231732cbde256ffa82734e049a172688430dce))
* **translation:** conjugate obligations, read ちゃいそう, ますね promises, やばい and drawn honorifics by use ([#100](https://github.com/sokcuri/hdTrans/issues/100)) ([7f15b8e](https://github.com/sokcuri/hdTrans/commit/7f15b8e469fdde8ad636b8737ea3d2104aa3b2e8))
* **translation:** decide the reading of (ら)れ once, before word choice ([#104](https://github.com/sokcuri/hdTrans/issues/104)) ([2757ed1](https://github.com/sokcuri/hdTrans/commit/2757ed12e1e6ddf72034576b30d10d1067874b42))
* **translation:** keep ぴょんと after a particle a sound, and add no copula after a finished utterance ([#109](https://github.com/sokcuri/hdTrans/issues/109)) ([6ca11e7](https://github.com/sokcuri/hdTrans/commit/6ca11e7bf4aa8d25a8208047a251ab91bd902e9e))
* **translation:** read drawn words and adnominal な before く words as the words (べーつに, ようなクサい相談) ([#113](https://github.com/sokcuri/hdTrans/issues/113)) ([b418fe9](https://github.com/sokcuri/hdTrans/commit/b418fe918542da8954fd9794fd5d076e499d87ef))
* **translation:** read stutters before kanji words, でも after counts, katakana endings and name に by use ([#127](https://github.com/sokcuri/hdTrans/issues/127)) ([c65d5e8](https://github.com/sokcuri/hdTrans/commit/c65d5e8bddcb0f2fb40f416526265d308b068eb2))
* **translation:** widen construction families to variant sentences: causative-passives, passives, giving verbs, habits, くせに and counterfactuals ([#105](https://github.com/sokcuri/hdTrans/issues/105)) ([fbfb77e](https://github.com/sokcuri/hdTrans/commit/fbfb77ef4602c940533d349691bed4d73d9b7b10))
* **translation:** write passives, potentials and the で of vehicles in forms Korean takes ([#119](https://github.com/sokcuri/hdTrans/issues/119)) ([b371916](https://github.com/sokcuri/hdTrans/commit/b3719162f182237df567ebcd77fee4bdccc9b36f))

## [0.5.1](https://github.com/sokcuri/hdTrans/compare/v0.5.0...v0.5.1) (2026-10-24)


### Bug Fixes

* **dict:** read internet slang, laughter and archaic attributive speech ([#83](https://github.com/sokcuri/hdTrans/issues/83)) ([c9449d2](https://github.com/sokcuri/hdTrans/commit/c9449d2a3a6ec9688cd05344ed90d9bc0beae757))
* **dict:** spell アルガルド as 아르가르드 and ユフィリア as 유필리아 in the name rows ([#85](https://github.com/sokcuri/hdTrans/issues/85)) ([e66745a](https://github.com/sokcuri/hdTrans/commit/e66745a746ac584747c6ae9682b974ec8fbf9150))
* **dict:** write Japanese broadcaster names as Korean usage does ([#95](https://github.com/sokcuri/hdTrans/issues/95)) ([bf45757](https://github.com/sokcuri/hdTrans/commit/bf457573e424d881425fb7d4fff39df3c3ac79c4))
* **layout:** keep symbol runs whole in their width and space them after a comma ([#77](https://github.com/sokcuri/hdTrans/issues/77)) ([6abda28](https://github.com/sokcuri/hdTrans/commit/6abda2807c5768a07980a4cb546f9ded1414eb34))
* **layout:** keep the main verb 捨てる spaced after a て form ([#97](https://github.com/sokcuri/hdTrans/issues/97)) ([ee1b5a8](https://github.com/sokcuri/hdTrans/commit/ee1b5a8a44089d4f1b6bebf8da1ae43121dd3d7f))
* **layout:** space an opening bracket after a word ([#89](https://github.com/sokcuri/hdTrans/issues/89)) ([fbb2c6b](https://github.com/sokcuri/hdTrans/commit/fbb2c6bfb6a97c53e1dde5c7b10dfcc80d241071))
* **release:** read causative-passives, repeated cries, slang and registers naturally and stop dropping source text ([8f906f3](https://github.com/sokcuri/hdTrans/commit/8f906f30dc4ca1e2dacdab4dd7f4f2c61af607ac))
* **sound:** write moans and cries as Korean writing does ([#88](https://github.com/sokcuri/hdTrans/issues/88)) ([7b923f4](https://github.com/sokcuri/hdTrans/commit/7b923f4e7f2f5492ceae2063cb29d15e1f6de0d9))
* **speech:** turn drawn predicates that end in っ into the soft form again ([#98](https://github.com/sokcuri/hdTrans/issues/98)) ([1e1123e](https://github.com/sokcuri/hdTrans/commit/1e1123e9475a3ee7a6563a0ec001abab9e4b4062))
* **translation:** correct lexical data, name renderings and capacity verb senses ([#91](https://github.com/sokcuri/hdTrans/issues/91)) ([8d70d81](https://github.com/sokcuri/hdTrans/commit/8d70d81a9e931a1bcb3a013f67ac183315c1f6bc))
* **translation:** keep ruby idioms outside the tag, read bag/big with a final consonant, いっぱい before filling verbs, and narrow そうだ and 国人 ([#79](https://github.com/sokcuri/hdTrans/issues/79)) ([ef66288](https://github.com/sokcuri/hdTrans/commit/ef662882c1dbc2f37468a8229a05de90aac132b4))
* **translation:** keep who acts in causative-passives, passives and giving verbs, and read ところだった, くせに and past counterfactuals ([#82](https://github.com/sokcuri/hdTrans/issues/82)) ([2f2b386](https://github.com/sokcuri/hdTrans/commit/2f2b3861b7b12a7b4d891f0bfe36b8929b8754dd))
* **translation:** keep words after passive and causative stems, and read なんかない, よーだ, ちょ、待っ and stretched greetings ([#78](https://github.com/sokcuri/hdTrans/issues/78)) ([cb0c1f7](https://github.com/sokcuri/hdTrans/commit/cb0c1f7fe7f3ec298b24f4103a6041db07031528))
* **translation:** read lone and repeated kanji, 〜先, kanji-noun な, katakana-spelled native words, もう before counts and quoting って as Korean writes them ([#92](https://github.com/sokcuri/hdTrans/issues/92)) ([4a7fc39](https://github.com/sokcuri/hdTrans/commit/4a7fc39835287e88ddc862bf5b5c0d285fa3e138))
* **translation:** read repeated predicates as cries and join 안 되다 and the auxiliary 버리다 ([#96](https://github.com/sokcuri/hdTrans/issues/96)) ([00dba3e](https://github.com/sokcuri/hdTrans/commit/00dba3e82d3ecf6bc41e09ea178756fafeca6d49))
* **translation:** read UI prompts, keigo, business mail, news and tech terms the way Korean writes them ([#84](https://github.com/sokcuri/hdTrans/issues/84)) ([0e8a83c](https://github.com/sokcuri/hdTrans/commit/0e8a83c4997b9b97f90492a2b4c5f8225ea79b06))
* **translation:** read 好き好き好き copy by copy, emphatic counts with も as (이)나, ちょっと before a request as 잠깐 and もう一人の as 또 다른 ([#81](https://github.com/sokcuri/hdTrans/issues/81)) ([46978eb](https://github.com/sokcuri/hdTrans/commit/46978eb10be12091390c5ee8cc228e5c8ce262b3))
* **translation:** stop dropping contracted forms, missing words, name suffixes and sentence-final tics, and ratchet the drops of the measured sets ([#94](https://github.com/sokcuri/hdTrans/issues/94)) ([b52917d](https://github.com/sokcuri/hdTrans/commit/b52917dea85e4e4119a7336f553e9f21367fe5c6))
* **web:** give the example menu a fixed width ([#93](https://github.com/sokcuri/hdTrans/issues/93)) ([e1e1b68](https://github.com/sokcuri/hdTrans/commit/e1e1b6895c8c0724dfa15547dec5e9182c335398))
* **word:** transliterate a joined katakana run once instead of at every step ([#87](https://github.com/sokcuri/hdTrans/issues/87)) ([a6f4205](https://github.com/sokcuri/hdTrans/commit/a6f4205d379372c23574f3f2c123c186b975e402))

## [0.5.0](https://github.com/sokcuri/hdTrans/compare/v0.4.7...v0.5.0) (2026-10-24)


### Features

* **release:** read spoken Japanese, repeated words and compounds naturally and move special cases into tables ([b962937](https://github.com/sokcuri/hdTrans/commit/b9629375265b1a7978e939a295dc88f5924e82ad))
* **tools:** measure the test-data documents and web examples, and audit an error rate per release ([#59](https://github.com/sokcuri/hdTrans/issues/59)) ([3169c5f](https://github.com/sokcuri/hdTrans/commit/3169c5f4e6e886161c245016c2b37af9b8ecd468))


### Bug Fixes

* **dict:** read a dictionary compound noun whole after a shorter noun row ([#69](https://github.com/sokcuri/hdTrans/issues/69)) ([c3260af](https://github.com/sokcuri/hdTrans/commit/c3260af34caa5419856d9bc13eb6a90658486c68))
* **dict:** read katakana spellings, phrase titles and idioms as the words they are ([#55](https://github.com/sokcuri/hdTrans/issues/55)) ([f6b1d58](https://github.com/sokcuri/hdTrans/commit/f6b1d58b5d17d496f0f91128d9c9d49bb918213d))
* **dict:** read 経験豊富 as an adjective noun before だ, な and よ ([#75](https://github.com/sokcuri/hdTrans/issues/75)) ([b79f46c](https://github.com/sokcuri/hdTrans/commit/b79f46c7eed881aad693c72bbb6857254fa62ad9))
* **rules:** resolve the rule lint warnings that change translations, or record why they stay ([#57](https://github.com/sokcuri/hdTrans/issues/57)) ([f1f95dd](https://github.com/sokcuri/hdTrans/commit/f1f95ddc5b8dac4ba3c42269c72db1471e2e487a))
* **sound:** stop four out-of-range reads in the contraction and drawl steps, and narrow farewell, 出る and quoting って readings ([#76](https://github.com/sokcuri/hdTrans/issues/76)) ([e061376](https://github.com/sokcuri/hdTrans/commit/e06137660f7610ceabeafe203e59dcb580f6614c))
* **translation:** attach particle-start glosses, read でーす as the copula and という after a sound as 하는 ([#74](https://github.com/sokcuri/hdTrans/issues/74)) ([6478f76](https://github.com/sokcuri/hdTrans/commit/6478f765ebff39e3804e57369ad544fb59eacc64))
* **translation:** attach particles and endings after a gloss that ends in a space ([#67](https://github.com/sokcuri/hdTrans/issues/67)) ([067117e](https://github.com/sokcuri/hdTrans/commit/067117ec30f43ab8ea45d128e822756ff214b385))
* **translation:** keep a katakana second self, read に向けて before a verb as 를 향해, XもYも as 도…도 and 後は before entrusting as 나머지는 ([#70](https://github.com/sokcuri/hdTrans/issues/70)) ([eb21876](https://github.com/sokcuri/hdTrans/commit/eb21876d59847c772d1694d5f4d7e4b4156ab3cb))
* **translation:** read kanji and kana spellings of grammatical words alike ([#71](https://github.com/sokcuri/hdTrans/issues/71)) ([408f590](https://github.com/sokcuri/hdTrans/commit/408f5907ef6d701e3cdc6ad63ecb993a5121191a))
* **translation:** read Latin-word particles, ruby spans, と、そうだ, ちゃったよ, いっぱい, honorific progressives, 頭 and province names ([#66](https://github.com/sokcuri/hdTrans/issues/66)) ([8315e27](https://github.com/sokcuri/hdTrans/commit/8315e27380433252dbe5ff8b7ae5e9230d1c325c))
* **translation:** read repeated words copy by copy and keep the spaces of the source ([#58](https://github.com/sokcuri/hdTrans/issues/58)) ([79f3958](https://github.com/sokcuri/hdTrans/commit/79f39582902be6eaeb049b64e1843e50577c8663))
* **translation:** read spoken contractions, sentence-final ね, ばいい questions and imperative よ ([#62](https://github.com/sokcuri/hdTrans/issues/62)) ([d71b9d3](https://github.com/sokcuri/hdTrans/commit/d71b9d3ef5daac6c6a8a5a245a7537adac5731d5))
* **translation:** read いう after a place as 言う and 누구 before the subject 가 as 누가 ([#56](https://github.com/sokcuri/hdTrans/issues/56)) ([05ef028](https://github.com/sokcuri/hdTrans/commit/05ef028fa8600986648c89a142c6236751b011a3))
* **translation:** read 回 after a number as 번 when it is stressed or counts an action in dialogue, and document the number rules ([#68](https://github.com/sokcuri/hdTrans/issues/68)) ([89870ed](https://github.com/sokcuri/hdTrans/commit/89870ed4340dac3d9e222f2611f4a013202b5fb9))
* **translation:** read 見て before ！ or ？ at the end of a sentence as 봐, not 보고 ([#64](https://github.com/sokcuri/hdTrans/issues/64)) ([87f89d3](https://github.com/sokcuri/hdTrans/commit/87f89d38cb2165e8fc288b64c3775968fe36830a))

## [0.4.7](https://github.com/sokcuri/hdTrans/compare/v0.4.6...v0.4.7) (2026-10-23)


### Features

* **tools:** surface budget, pass experiments and pass mutation check ([#46](https://github.com/sokcuri/hdTrans/issues/46)) ([761e3ae](https://github.com/sokcuri/hdTrans/commit/761e3aea61999bc5f6eb771fad48257a8276a0d0))


### Bug Fixes

* **release:** read past でしょ, っす, よかった and quoted と naturally and move special cases into tables ([02cfde8](https://github.com/sokcuri/hdTrans/commit/02cfde856bc71da1f86b822336ef4034f07a9cc5))
* **translation:** read stretched words, past でしょ, よかった, counts and humming as Korean writes them ([#49](https://github.com/sokcuri/hdTrans/issues/49)) ([2521760](https://github.com/sokcuri/hdTrans/commit/25217607766849e826169b84cd88d7baa9d7d480))
* **translation:** stop passes that misread と words, 夢で, いう, quoted greetings, であった and verse lines; fix 枚目, ages, っす, polite でしょ and bowls ([#50](https://github.com/sokcuri/hdTrans/issues/50)) ([8d57711](https://github.com/sokcuri/hdTrans/commit/8d57711a6f04b62326f713301a818008194bdf6a))

## [0.4.6](https://github.com/sokcuri/hdTrans/compare/v0.4.5...v0.4.6) (2026-10-23)


### Bug Fixes

* **release:** read numbers, questions and cries naturally and harden the engine ([177b3c4](https://github.com/sokcuri/hdTrans/commit/177b3c44ec5ba2015f4b09a0511e839ec25dcf8a))
* **release:** read numbers, questions and cries naturally and harden the engine ([#45](https://github.com/sokcuri/hdTrans/issues/45)) ([177b3c4](https://github.com/sokcuri/hdTrans/commit/177b3c44ec5ba2015f4b09a0511e839ec25dcf8a))
* **translation:** read counts, labels, cries and questions as Korean games write them ([#44](https://github.com/sokcuri/hdTrans/issues/44)) ([588508d](https://github.com/sokcuri/hdTrans/commit/588508d047d77c37464cc5e800dc8f04fce562f9))

## [0.4.5](https://github.com/sokcuri/hdTrans/compare/v0.4.4...v0.4.5) (2026-10-23)


### Bug Fixes

* **release:** read names, honorifics and table layouts more naturally ([43df625](https://github.com/sokcuri/hdTrans/commit/43df625a6f982eb09c400b879d8ec139d9ae28f9))
* **release:** read names, honorifics and table layouts more naturally ([#37](https://github.com/sokcuri/hdTrans/issues/37)) ([43df625](https://github.com/sokcuri/hdTrans/commit/43df625a6f982eb09c400b879d8ec139d9ae28f9))
* **translation:** read names, words, honorifics and layouts more naturally ([#36](https://github.com/sokcuri/hdTrans/issues/36)) ([80deed4](https://github.com/sokcuri/hdTrans/commit/80deed40ecbe81b7061c780c181b548cb4105e93))
* **web:** list the examples under their published Korean titles ([#31](https://github.com/sokcuri/hdTrans/issues/31)) ([8abd50b](https://github.com/sokcuri/hdTrans/commit/8abd50b1227b9d66f8e58539e3485843c722dbe7))

## [0.4.4](https://github.com/sokcuri/hdTrans/compare/v0.4.3...v0.4.4) (2026-10-22)


### Bug Fixes

* **release:** read dialogue, narration and scenes more naturally ([d47bffb](https://github.com/sokcuri/hdTrans/commit/d47bffb36ef0b5f61b1b820c59a939995c5ed189))
* **translation:** refine senses, grammar, aspect, colloquial speech, names and scenes ([#29](https://github.com/sokcuri/hdTrans/issues/29)) ([4cc0eb5](https://github.com/sokcuri/hdTrans/commit/4cc0eb5ed90f094fdff101e3ad2edf8b5c00d6e7))

## [0.4.3](https://github.com/sokcuri/hdTrans/compare/v0.4.2...v0.4.3) (2026-10-22)


### Bug Fixes

* **release:** make game dialogue read like spoken Korean ([c84cc83](https://github.com/sokcuri/hdTrans/commit/c84cc83d8c40946d599b826d0f097517c8af9371))
* **translation:** read game dialogue endings, contractions and senses the spoken way ([#27](https://github.com/sokcuri/hdTrans/issues/27)) ([f1446b5](https://github.com/sokcuri/hdTrans/commit/f1446b5ea4d3b341a97ca6c498a58e0e11792e3c))

## [0.4.2](https://github.com/sokcuri/hdTrans/compare/v0.4.1...v0.4.2) (2026-10-21)


### Bug Fixes

* **release:** read casual dialogue and Japanese grammar more naturally ([cea0f4a](https://github.com/sokcuri/hdTrans/commit/cea0f4a5cbfb6b55559d4273cd11c573766c4a7b))
* **translation:** read casual speech, imperatives and grammar patterns the Korean way ([#25](https://github.com/sokcuri/hdTrans/issues/25)) ([27c25fa](https://github.com/sokcuri/hdTrans/commit/27c25fae4629ca919d4d755a3862de1df69ef212))

## [0.4.1](https://github.com/sokcuri/hdTrans/compare/v0.4.0...v0.4.1) (2026-10-21)


### Bug Fixes

* **release:** keep the plain speech of quoted lines by default ([4c7bf3b](https://github.com/sokcuri/hdTrans/commit/4c7bf3b7aa7f9acbd4148a90a9257e2a3ee8ac21))
* **speech:** keep the plain -다 of quoted speech by default ([#23](https://github.com/sokcuri/hdTrans/issues/23)) ([8dce347](https://github.com/sokcuri/hdTrans/commit/8dce347b608c1d1887550d8b7aa406fcf3a5e482))

## [0.4.0](https://github.com/sokcuri/hdTrans/compare/v0.3.2...v0.4.0) (2026-10-21)


### Features

* **release:** soften dialogue and keep the spoken style of Japanese text ([2d9f16b](https://github.com/sokcuri/hdTrans/commit/2d9f16b3848c835dcf3f5db5f00c3d12bc27cfa9))
* **speech:** soften spoken lines and read stutters, drawls and spelled-out words ([#21](https://github.com/sokcuri/hdTrans/issues/21)) ([d7fec1b](https://github.com/sokcuri/hdTrans/commit/d7fec1bfb68fb343650edb8bf816892dbe597fc2))

## [0.3.2](https://github.com/sokcuri/hdTrans/compare/v0.3.1...v0.3.2) (2026-10-21)


### Bug Fixes

* **release:** improve Japanese word recognition and Korean grammar ([eba3f26](https://github.com/sokcuri/hdTrans/commit/eba3f2624816ec47317d0930abb01d15a0149e7d))
* **translation:** correct lexical senses, colloquial forms and Korean inflection ([#19](https://github.com/sokcuri/hdTrans/issues/19)) ([2af8df2](https://github.com/sokcuri/hdTrans/commit/2af8df239d15b300f832c33e44acfccb44d2ad71))

## [0.3.1](https://github.com/sokcuri/hdTrans/compare/v0.3.0...v0.3.1) (2026-10-20)


### Bug Fixes

* **cli:** show the engine version in the help header ([5226127](https://github.com/sokcuri/hdTrans/commit/522612701b93606b939cc386301bf2bf51088ba8))
* **cli:** show the engine version in the help header ([#17](https://github.com/sokcuri/hdTrans/issues/17)) ([dd1ebd4](https://github.com/sokcuri/hdTrans/commit/dd1ebd4cdc0b53c54e46a32fbef72ae65fae65f3))

## [0.3.0](https://github.com/sokcuri/hdTrans/compare/v0.2.1...v0.3.0) (2026-10-20)


### Features

* **rules:** carry each local rule in the dictionary row that names it ([68de569](https://github.com/sokcuri/hdTrans/commit/68de569bc2146487639dc75a4c9490ceb2371158))
* **rules:** carry each local rule in the dictionary row that names it ([#15](https://github.com/sokcuri/hdTrans/issues/15)) ([e64f0c1](https://github.com/sokcuri/hdTrans/commit/e64f0c1f28f0c828350503f22932127837e1751d))

## [0.2.1](https://github.com/sokcuri/hdTrans/compare/v0.2.0...v0.2.1) (2026-10-20)


### Bug Fixes

* **release:** finish publication after immutable tag creation ([d999452](https://github.com/sokcuri/hdTrans/commit/d9994524d5823980bf0cd54c49e823465dfbed0d))
* **release:** promote translation quality and JavaScript metadata fixes ([54d3deb](https://github.com/sokcuri/hdTrans/commit/54d3debfa007d1fd6fb4c63db6aa0f00ba82c7ed))
* **release:** publish stable tags through one automatic pipeline ([e8aa575](https://github.com/sokcuri/hdTrans/commit/e8aa575c44d1784b9f333004c4b03ddb60d299f6))
* **release:** skip direct main pushes without promotion PRs ([9c6a676](https://github.com/sokcuri/hdTrans/commit/9c6a676b7014b8e511223eb009ff9705b3b5d3bc))
* **translation:** integrate reviewed translation fixes and benchmarks ([#14](https://github.com/sokcuri/hdTrans/issues/14)) ([4187a08](https://github.com/sokcuri/hdTrans/commit/4187a08c5995336b6db75344003ea5a6e6b27761))
* **web:** add six existing Narou examples ([e35e566](https://github.com/sokcuri/hdTrans/commit/e35e566db37482fb55a140bd69219e50ca8e8bf1))
* **web:** restore example catalog and reject missing payloads ([1a32fa3](https://github.com/sokcuri/hdTrans/commit/1a32fa39919ba97ec0b9d4b7c75379fe78e1c164))

## [0.2.0](https://github.com/sokcuri/hdTrans/compare/v0.1.1...v0.2.0) (2026-10-19)


### Features

* **dict:** improve lexical entries and colloquial endings ([#5](https://github.com/sokcuri/hdTrans/issues/5)) ([85bd376](https://github.com/sokcuri/hdTrans/commit/85bd376e6f5352e7610ee7b370b1fc01bfc7eb5b))
* **release:** publish lexical improvements and compatibility coverage as 0.2.0 ([a18f722](https://github.com/sokcuri/hdTrans/commit/a18f722bd670a78ee0c8873349458f8d745dc7b9))

## 0.1.1 (2026-10-19)


### Features

* integrate TypeScript API and npm nightly packages ([cd9c2cf](https://github.com/sokcuri/hdTrans/commit/cd9c2cfa45dceac7330ca343a63aca111acce045))
* **wasm:** add typed API, npm CLI and Ehnd execution traces ([aca2bbf](https://github.com/sokcuri/hdTrans/commit/aca2bbfdbf02142aa07296a74f82a0a9bc2ae678))


### Bug Fixes

* **build:** pass native Windows paths to the Framework compiler ([05de687](https://github.com/sokcuri/hdTrans/commit/05de687d38fa84acba0a124fb2a1fb30f54561de))
* ezTrans 오역 사례의 어휘와 좁은 문맥 조립 교정 ([6598f79](https://github.com/sokcuri/hdTrans/commit/6598f7975e7a3b76482d57c84f5e798c130082cb))
* **release:** finish standalone distribution and automatic publishing ([348e653](https://github.com/sokcuri/hdTrans/commit/348e6536133e05e051a50734d3c4393ae3ca1de6))
* **release:** publish standalone distributions as 0.1.1 ([be9ffc1](https://github.com/sokcuri/hdTrans/commit/be9ffc1777df0fe10771334f321fc058c346e9da))
* **release:** publish standalone distributions as 0.1.1 ([be9ffc1](https://github.com/sokcuri/hdTrans/commit/be9ffc1777df0fe10771334f321fc058c346e9da))
* **release:** start GitHub releases above the published npm version ([3f3fcf5](https://github.com/sokcuri/hdTrans/commit/3f3fcf59c463a2269c9a4cfaa6bd1b40e305f8a2))
* **rules:** clean unreachable numeric-theme branches and ending pattern ([c9bce18](https://github.com/sokcuri/hdTrans/commit/c9bce187583036abcba42144aa9d3260544f0909))
* **rules:** constrain arithmetic, body and counter senses ([fbf98fd](https://github.com/sokcuri/hdTrans/commit/fbf98fd0b3f45831e270bda5acc2f114fb207e8b))
* **rules:** constrain food, kindness, quoted-name and limit senses ([8357dda](https://github.com/sokcuri/hdTrans/commit/8357ddaf8aae095bfd0b10337e52f1dee185ff08))
* **rules:** correct ending fields and remove inert alternatives ([bd8a5d0](https://github.com/sokcuri/hdTrans/commit/bd8a5d0e6cb24d081c979a914574f78a0d167d73))
* **rules:** correct frequent sense and colloquial negation choices ([e4eddd2](https://github.com/sokcuri/hdTrans/commit/e4eddd2f8a14ad56871fdab1f76aff89924dd2a8))
* **rules:** correct numeric fields, spelling and country counter ([c00e8b9](https://github.com/sokcuri/hdTrans/commit/c00e8b96886109666985b293a601804770daf7c6))
* **rules:** correct particle context checks and remove dead alternatives ([666db37](https://github.com/sokcuri/hdTrans/commit/666db376f55d3379f0222d4450ac3e8dda3f9283))
* **rules:** correct quotation, noun offsets and grammar fields ([ba8bb97](https://github.com/sokcuri/hdTrans/commit/ba8bb978ef57f7ba5a4c067147c251200e2312cc))
* **rules:** correct quoted endings and explicit subject promises ([e3249d8](https://github.com/sokcuri/hdTrans/commit/e3249d8ffaaa4a94f62eb8f91d8e168b7d2500e0))
* **rules:** distinguish discourse cues from referents and places ([5bf3969](https://github.com/sokcuri/hdTrans/commit/5bf3969ebbea4d63dd49dee1ef6a9e13451126a1))
* **rules:** distinguish extra quantities from times and connectors ([2b2caea](https://github.com/sokcuri/hdTrans/commit/2b2caea10a81e859eb9b8d3d18e40eb5e174d7bd))
* **rules:** distinguish home, spatial, deictic and lexical senses ([34c4f1e](https://github.com/sokcuri/hdTrans/commit/34c4f1eb5eb6f42d64a6af9eec2d61326a144f97))
* **rules:** distinguish literal objects, destinations and means ([1dfbd4f](https://github.com/sokcuri/hdTrans/commit/1dfbd4ff56bf4206282dc264d829eb1194197677))
* **rules:** guard invitation and greeting choices by context ([6a469eb](https://github.com/sokcuri/hdTrans/commit/6a469eb98b81fc03dae8c62cc372df3af451eb3c))
* **rules:** keep sightseeing and glance expressions nominal ([863a013](https://github.com/sokcuri/hdTrans/commit/863a013b1a0a0e565827385052b161359c3f8b01))
* **rules:** keep the provider as subject across benefactive objects ([c19c79a](https://github.com/sokcuri/hdTrans/commit/c19c79a1a42063fe56cd10e02546cafe2149994e))
* **rules:** narrow benefactive requests and repair honorific endings ([05a76df](https://github.com/sokcuri/hdTrans/commit/05a76df27fd933ed4b5340a15f68c363732752d6))
* **rules:** preserve concessive links and conditional connectives ([a9881b7](https://github.com/sokcuri/hdTrans/commit/a9881b7a905ff9846163f328d318b2c072152c03))
* **rules:** preserve contrast, subset and upward movement meanings ([84cd4b7](https://github.com/sokcuri/hdTrans/commit/84cd4b7cceada7854ba8f4eaa47a58cd4377b0f2))
* **rules:** preserve inclusive pronouns and relative-time particles ([b68a8d5](https://github.com/sokcuri/hdTrans/commit/b68a8d5ba59cf83bd8cfd43b3e8e2f7b6d484fba))
* **rules:** preserve pronouns, spatial gaps and following actions ([e15eb85](https://github.com/sokcuri/hdTrans/commit/e15eb850e906e922b87625eef560dc2a8549a051))
* **rules:** preserve species-specific flower counters ([523c820](https://github.com/sokcuri/hdTrans/commit/523c82053bef801c251cd1b9d50e777efc85555f))
* **rules:** preserve the noun before auxiliary のみ ([afbad96](https://github.com/sokcuri/hdTrans/commit/afbad96ba21311bb2242b2cceeb7d8a97b8183d1))
* **rules:** remove inert honorific checks and match the gozaru stem ([432d49f](https://github.com/sokcuri/hdTrans/commit/432d49fc50d1aa5beba2bcc71a9d472f2005c127))
* **rules:** repair low-frequency senses and redundant branches ([9abb041](https://github.com/sokcuri/hdTrans/commit/9abb041c30984f092bede548eb8f41e8404c0c40))
* **rules:** repair remaining kana-theme comparisons and dead conditions ([44c7404](https://github.com/sokcuri/hdTrans/commit/44c7404d4efea24549347d6cc4e3c9aabefd9a16))
* **rules:** retain negation, concessives and literal predicate senses ([5ce8e62](https://github.com/sokcuri/hdTrans/commit/5ce8e6213d9943be2177249886b7e4d46b55a00e))
* **rules:** retain transitive and contextual noun senses ([7e3e170](https://github.com/sokcuri/hdTrans/commit/7e3e17061e5a607a953eb73aad1a9b28ddb63ad2))
* **rules:** revert broad emotion sense activation after e2e review ([2cddb6e](https://github.com/sokcuri/hdTrans/commit/2cddb6e7145969e28c6302fd9a36baa94f9c3b6e))
* **rules:** revert jointly regressed quantity and age restrictions ([d538e1a](https://github.com/sokcuri/hdTrans/commit/d538e1ad5425b2013e10cfa80aa743b5e70cdf52))
* **rules:** revert particle changes rejected by both e2e judges ([c7b6409](https://github.com/sokcuri/hdTrans/commit/c7b640985203c777bb09d8073ef374c23ed886a3))
* **rules:** separate particle means, companions and conditions ([e7d9aa1](https://github.com/sokcuri/hdTrans/commit/e7d9aa1f800b1a0fc939c53e46d7de8c18ee0062))


### Reverts

* **rules:** preserve ellipsis-separated あれ interjections ([e2b3c12](https://github.com/sokcuri/hdTrans/commit/e2b3c12e42f0c215b7eab1f713707e74f7e40856))
* **rules:** withdraw benefactive and destination restrictions after e2e review ([511c957](https://github.com/sokcuri/hdTrans/commit/511c95798509ed8b88eedd913fc3a8855dcd1340))
