//----------------------------------------------------------------------------
//! @file   RandomEngine.h
//! @brief  std::mt19937_64 を包み、シードの管理・名前付きの独立した乱数列・各種分布・シャッフルを提供するクラス
//! @detail 固定シードで初期化すると同じ乱数列を再現でき、エントロピーで初期化すると実行のたびに違う乱数列になります。
//!         stream で作る乱数列は、同じシードと同じ名前の組から常に同じ系列になります。
//!         [例] auto& rng = RandomEngine::tls(); int x = rng.uniformInt(1, 6); auto lootRng = rng.stream("loot");
//----------------------------------------------------------------------------
#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <limits>
#include <random>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

//============================================================================
//! std::mt19937_64 を包み、シードの管理・名前付きの独立した乱数列・各種分布・シャッフルを提供するクラス
//! @detail 実数の値は double で返します。uniform01 で 53 ビットの精度を保つためです。
//============================================================================
class RandomEngine {
public:
    using engine_type = std::mt19937_64;

    //--------------------------------------------------------------
    //! @name シード
    //--------------------------------------------------------------
    //!@{

    //  std::random_device と時刻などを混ぜたエントロピーで初期化する。実行のたびに違う乱数列になる
    RandomEngine() { reseedFromEntropy(); }

    //  固定シードで初期化する。同じシードからは同じ乱数列になる
    //! @param [in] seed シード
    explicit RandomEngine(uint64_t seed) { reseed(seed); }

    //  ログに残すための代表シードを返す
    //! @return 固定シードで初期化した場合はそのシード。エントロピーで初期化した場合は、エントロピーから求めた代表値
    //! @detail エントロピーで初期化した場合、この値を reseed に渡しても同じ乱数列にはなりません。
    //!         stream で作る乱数列はこの値から求めるため、そちらは同じ系列を再現できます。
    [[nodiscard]] uint64_t seedValue() const noexcept { return seed_value_; }

    //  固定シードで初期化し直す
    //! @param [in] seed シード
    void reseed(uint64_t seed) {
        seed_value_ = seed;
        eng_.seed(seed_value_);
    }

    //  エントロピーで初期化し直す
    void reseedFromEntropy() {
        auto [mix, representative] = makeSeedSeqFromEntropy();
        seed_value_ = representative;
        std::seed_seq seq(mix.begin(), mix.end());
        eng_.seed(seq);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 乱数の生成
    //--------------------------------------------------------------
    //!@{

    //  分布を通さない 64 ビットの乱数を返す
    uint64_t u64() { return eng_(); }

    //  [0,1) の一様な実数を返す
    double uniform01() {
        // double の仮数部の精度 (53 ビット) をすべて乱数で埋める
        return std::generate_canonical<double, 53>(eng_);
    }

    //  (0,1) の一様な実数を返す。0 と 1 を含まない
    double uniform01Open() {
        // generate_canonical は丸めで 1.0 を返す実装があるため、0 と並べて 1 も除外する
        double x;
        do { x = uniform01(); } while (x == 0.0 || x == 1.0);
        return x;
    }

    //  [lo, hi] の一様な整数を返す。両端を含む
    //! @param [in] lo 最小値
    //! @param [in] hi 最大値。lo 以上にする
    template <class Int>
    Int uniformInt(Int lo, Int hi) {
        static_assert(std::is_integral_v<Int>, "uniformInt requires integral type");
        std::uniform_int_distribution<Int> dist(lo, hi);
        return dist(eng_);
    }

    //  [lo, hi) の一様な実数を返す。hi は含まない
    //! @param [in] lo 最小値
    //! @param [in] hi 上限。この値は返らない
    double uniformReal(double lo, double hi) {
        // 上限を hi の1つ手前の表現可能な値にして、丸めで hi が返ることを防ぐ
        std::uniform_real_distribution<double> dist(lo, std::nextafter(hi, std::numeric_limits<double>::lowest()));
        return dist(eng_);
    }

    //  確率 p で true を返す
    //! @param [in] p true になる確率 (0〜1)
    bool bernoulli(double p) {
        std::bernoulli_distribution dist(p);
        return dist(eng_);
    }

    //  正規分布 N(mean, stddev^2) に従う実数を返す
    //! @param [in] mean   平均
    //! @param [in] stddev 標準偏差
    double normal(double mean = 0.0, double stddev = 1.0) {
        std::normal_distribution<double> dist(mean, stddev);
        return dist(eng_);
    }

    //  重みに比例した確率で添字を1つ返す
    //! @param [in] weights 各添字の重み。負の値は不可で、合計が正である必要がある
    size_t weightedIndex(std::span<const double> weights) {
        std::discrete_distribution<size_t> dist(weights.begin(), weights.end());
        return dist(eng_);
    }

    //  重みに比例した確率で添字を1つ返す
    //! @param [in] weights 各添字の重み。負の値は不可で、合計が正である必要がある
    size_t weightedIndex(const std::vector<double>& weights) {
        return weightedIndex(std::span<const double>(weights.data(), weights.size()));
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 要素の並べ替えと抽出
    //--------------------------------------------------------------
    //!@{

    //  イテレーターの範囲の要素を無作為に並べ替える
    //! @param [in] first 範囲の先頭
    //! @param [in] last  範囲の終端
    template <class It>
    void shuffle(It first, It last) {
        std::shuffle(first, last, eng_);
    }

    //  コンテナの全要素を無作為に並べ替える
    //! @param [in] c 並べ替えるコンテナ。内容は書き換えられる
    template <class Container>
    void shuffle(Container& c) { shuffle(c.begin(), c.end()); }

    //  範囲から n 個を重複なしで選び、out へ書き出す。元の範囲は変えない
    //! @param [in]  first 範囲の先頭
    //! @param [in]  last  範囲の終端
    //! @param [out] out   選んだ要素の書き出し先
    //! @param [in]  n     選ぶ個数。範囲の要素数より多い場合は全要素
    template <class It, class OutIt>
    void sample(It first, It last, OutIt out, size_t n) {
        std::sample(first, last, out, n, eng_);
    }

    //  コンテナから1要素を無作為に選んで返す
    //! @param [in] c 選ぶ元のコンテナ。空のコンテナは渡せない
    template <class Container>
    decltype(auto) choice(const Container& c) {
        size_t idx = uniformInt<size_t>(0, c.size() - 1);
        return c[idx];
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 独立した乱数列
    //--------------------------------------------------------------
    //!@{

    //  名前から、このインスタンスと独立した乱数列を作る
    //! @param  [in] tag 乱数列の名前 [例] "loot"
    //! @return 代表シードと名前のハッシュを混ぜたシードで初期化した新しいインスタンス
    //! @detail 同じ代表シードと同じ名前の組からは、常に同じ系列になります。
    RandomEngine stream(std::string_view tag) const {
        uint64_t tagHash = fnv1a64(tag);
        uint64_t subSeed = splitmix64(seed_value_ ^ tagHash);
        return RandomEngine(subSeed);
    }

    //  スレッドごとに1つずつある既定のインスタンスを返す。エントロピーで初期化される
    static RandomEngine& tls() {
        thread_local RandomEngine s_tls;
        return s_tls;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 基礎エンジンの取得
    //--------------------------------------------------------------
    //!@{

    //  標準ライブラリの分布を直接使う場合のために、内部の std::mt19937_64 を返す
    engine_type& engine() noexcept { return eng_; }

    //  標準ライブラリの分布を直接使う場合のために、内部の std::mt19937_64 を返す
    const engine_type& engine() const noexcept { return eng_; }

    //!@}
    //--------------------------------------------------------------
    //! @name 乱数の状態
    //--------------------------------------------------------------
    //!@{

private:
    engine_type eng_{};
    uint64_t    seed_value_{ 0 };    //!< seedValue で返す代表シード

    //!@}
    //--------------------------------------------------------------
    //! @name シードの計算
    //--------------------------------------------------------------
    //!@{

    //  SplitMix64 の混合関数。入力の近い値を、ビットの偏りが少ない 64 ビット値へ広げる
    //! @param [in] x 混ぜる値
    static uint64_t splitmix64(uint64_t x) {
        x += 0x9E3779B97F4A7C15ull;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
        return x ^ (x >> 31);
    }

    //  FNV-1a の 64 ビット版で、乱数列の名前をハッシュ値にする
    //! @param [in] s 乱数列の名前
    static uint64_t fnv1a64(std::string_view s) {
        uint64_t h = 1469598103934665603ull;
        for (unsigned char c : s) {
            h ^= c;
            h *= 1099511628211ull;
        }
        return h;
    }

    //  std::seed_seq の材料にする32ビット値の列と、代表シードを作る
    //! @return first は std::random_device の16語に、代表シードと時刻を2語ずつ足した20語。second は代表シード
    //! @detail std::random_device の品質は実装に依存するため、時刻・変数のアドレス・呼び出し回数から作った値も混ぜます。
    static std::pair<std::array<uint32_t, 16 + 4>, uint64_t> makeSeedSeqFromEntropy() {
        std::random_device rd;
        constexpr size_t kWords = 16;
        std::array<uint32_t, kWords> seed_data{};
        for (size_t i = 0; i < kWords; ++i) seed_data[i] = rd();

        auto now = static_cast<uint64_t>(
            std::chrono::high_resolution_clock::now().time_since_epoch().count());

        uint64_t addr = splitmix64(reinterpret_cast<uintptr_t>(&seed_data) ^
            reinterpret_cast<uintptr_t>(&now));

        // 同じ時刻に続けて初期化しても代表シードが重ならないように、呼び出し回数も混ぜる
        static uint64_t counter = 0;
        uint64_t cnt = ++counter;

        uint64_t representative = 0;
        for (auto w : seed_data) representative = splitmix64(representative ^ w);
        representative ^= splitmix64(now);
        representative ^= splitmix64(addr);
        representative ^= splitmix64(cnt);

        std::array<uint32_t, kWords + 4> mix{};
        std::copy(seed_data.begin(), seed_data.end(), mix.begin());
        mix[kWords + 0] = static_cast<uint32_t>(representative);
        mix[kWords + 1] = static_cast<uint32_t>(representative >> 32);
        mix[kWords + 2] = static_cast<uint32_t>(now);
        mix[kWords + 3] = static_cast<uint32_t>(now >> 32);

        // std::seed_seq はコピーも移動もできないため、材料の配列を返して呼び出し側で組み立てる
        return { mix, representative };
    }

    //!@}
};
