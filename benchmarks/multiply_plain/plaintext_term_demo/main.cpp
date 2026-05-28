#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "seal/seal.h"

using namespace std;
using namespace seal;
using namespace std::chrono;


namespace
{
struct Options
{
    size_t poly_modulus_degree = 4096;
    size_t a_terms = 1;
    size_t b_terms = 1;
    size_t iterations = 10000;
    size_t trial_count = 5;
    bool csv_output = false;
    bool prepared_plain_ntt = false;
    bool prepared_cipher_ntt = false;
    bool accumulate = false;
    bool ntt_accumulate = false;
    size_t plain_list_size = 1;
    size_t ciphertext_list_size = 1;
};

Options parse_options(int argc, char **argv)
{
    Options options;

    vector<string> positional_args;
    for (int i = 1; i < argc; ++i)
    {
        const string arg = argv[i];
        if (arg == "--csv")
        {
            options.csv_output = true;
            continue;
        }
        if (arg == "--prepared-plain-ntt")
        {
            options.prepared_plain_ntt = true;
            continue;
        }
        if (arg == "--prepared-plain-cipher-ntt")
        {
            options.prepared_plain_ntt = true;
            options.prepared_cipher_ntt = true;
            continue;
        }
        if (arg == "--accumulate" || arg == "--ntt-accumulate")
        {
            if (i + 2 >= argc)
            {
                throw invalid_argument("--accumulate and --ntt-accumulate require plain_list_size and ciphertext_list_size");
            }
            options.accumulate = true;
            options.ntt_accumulate = (arg == "--ntt-accumulate");
            options.plain_list_size = stoull(argv[++i]);
            options.ciphertext_list_size = stoull(argv[++i]);
            continue;
        }
        positional_args.push_back(arg);
    }

    if (!positional_args.empty())
    {
        options.poly_modulus_degree = stoull(positional_args[0]);
    }
    if (positional_args.size() > 1)
    {
        options.a_terms = stoull(positional_args[1]);
    }
    if (positional_args.size() > 2)
    {
        options.b_terms = stoull(positional_args[2]);
    }
    if (positional_args.size() > 3)
    {
        options.iterations = stoull(positional_args[3]);
    }
    if (positional_args.size() > 4)
    {
        options.trial_count = stoull(positional_args[4]);
    }

    if (!options.poly_modulus_degree || !options.a_terms || !options.b_terms || !options.iterations || !options.trial_count)
    {
        throw invalid_argument("all numeric arguments must be positive");
    }
    if (!options.plain_list_size || !options.ciphertext_list_size)
    {
        throw invalid_argument("list sizes must be positive");
    }
    if (options.prepared_cipher_ntt && !options.prepared_plain_ntt)
    {
        throw invalid_argument("prepared ciphertext NTT mode requires prepared plaintext NTT");
    }

    return options;
}

const char *mode_name(const Options &options)
{
    if (options.ntt_accumulate)
    {
        return "ntt_accumulate";
    }
    if (options.accumulate)
    {
        return "normal_accumulate";
    }
    if (options.prepared_cipher_ntt)
    {
        return "prepared_plain_cipher_ntt";
    }
    return options.prepared_plain_ntt ? "prepared_plain_ntt" : "normal";
}

Plaintext make_dense_prefix_plaintext(size_t term_count)
{
    Plaintext plain;
    plain.resize(term_count);
    for (size_t i = 0; i < term_count; ++i)
    {
        plain[i] = static_cast<uint64_t>((i % 13) + 1);
    }
    return plain;
}

Plaintext make_dense_prefix_plaintext(size_t term_count, size_t seed)
{
    Plaintext plain;
    plain.resize(term_count);
    for (size_t i = 0; i < term_count; ++i)
    {
        plain[i] = static_cast<uint64_t>(((i + seed) % 13) + 1);
    }
    return plain;
}

string describe_plaintext_prefix(const Plaintext &plain, size_t count)
{
    ostringstream oss;
    oss << "[";
    const size_t limit = min(count, plain.coeff_count());
    for (size_t i = 0; i < limit; ++i)
    {
        if (i)
        {
            oss << ", ";
        }
        oss << plain[i];
    }
    if (plain.coeff_count() > limit)
    {
        oss << ", ...";
    }
    oss << "]";
    return oss.str();
}

vector<uint64_t> expected_prefix_product(
    const Plaintext &plain_a, const Plaintext &plain_b, size_t coeff_count, uint64_t plain_modulus)
{
    vector<uint64_t> expected(coeff_count, 0);
    for (size_t i = 0; i < plain_a.coeff_count(); ++i)
    {
        for (size_t j = 0; j < plain_b.coeff_count(); ++j)
        {
            const size_t raw_degree = i + j;
            const size_t degree = raw_degree % coeff_count;
            const bool wraps = raw_degree >= coeff_count;
            const uint64_t term = (plain_a[i] * plain_b[j]) % plain_modulus;

            if (wraps)
            {
                expected[degree] = (expected[degree] + plain_modulus - term) % plain_modulus;
            }
            else
            {
                expected[degree] = (expected[degree] + term) % plain_modulus;
            }
        }
    }
    return expected;
}

void add_expected_product_inplace(
    const Plaintext &plain_a, const Plaintext &plain_b, vector<uint64_t> &expected, uint64_t plain_modulus)
{
    const size_t coeff_count = expected.size();
    for (size_t i = 0; i < plain_a.coeff_count(); ++i)
    {
        for (size_t j = 0; j < plain_b.coeff_count(); ++j)
        {
            const size_t raw_degree = i + j;
            const size_t degree = raw_degree % coeff_count;
            const bool wraps = raw_degree >= coeff_count;
            const uint64_t term = (plain_a[i] * plain_b[j]) % plain_modulus;

            if (wraps)
            {
                expected[degree] = (expected[degree] + plain_modulus - term) % plain_modulus;
            }
            else
            {
                expected[degree] = (expected[degree] + term) % plain_modulus;
            }
        }
    }
}

void multiply_plain_prepared_ntt_inplace(
    const Evaluator &evaluator, Ciphertext &encrypted, const Plaintext &plain_ntt)
{
    if (encrypted.is_ntt_form())
    {
        throw invalid_argument("encrypted must be in normal form");
    }
    if (!plain_ntt.is_ntt_form())
    {
        throw invalid_argument("plain_ntt must be in NTT form");
    }
    if (encrypted.parms_id() != plain_ntt.parms_id())
    {
        throw invalid_argument("encrypted and plain_ntt parameter mismatch");
    }

    evaluator.multiply_plain_inplace(encrypted, plain_ntt);
}

void multiply_plain_prepared_plain_cipher_ntt_inplace(
    const Evaluator &evaluator, Ciphertext &encrypted_ntt, const Plaintext &plain_ntt)
{
    if (!encrypted_ntt.is_ntt_form())
    {
        throw invalid_argument("encrypted_ntt must be in NTT form");
    }
    if (!plain_ntt.is_ntt_form())
    {
        throw invalid_argument("plain_ntt must be in NTT form");
    }
    if (encrypted_ntt.parms_id() != plain_ntt.parms_id())
    {
        throw invalid_argument("encrypted_ntt and plain_ntt parameter mismatch");
    }

    evaluator.multiply_plain_inplace(encrypted_ntt, plain_ntt);
    evaluator.transform_from_ntt_inplace(encrypted_ntt);
}

Ciphertext multiply_plain_ntt_product(
    const Evaluator &evaluator, const Ciphertext &encrypted_ntt, const Plaintext &plain_ntt)
{
    if (!encrypted_ntt.is_ntt_form())
    {
        throw invalid_argument("encrypted_ntt must be in NTT form");
    }
    if (!plain_ntt.is_ntt_form())
    {
        throw invalid_argument("plain_ntt must be in NTT form");
    }
    if (encrypted_ntt.parms_id() != plain_ntt.parms_id())
    {
        throw invalid_argument("encrypted_ntt and plain_ntt parameter mismatch");
    }

    Ciphertext product = encrypted_ntt;
    evaluator.multiply_plain_inplace(product, plain_ntt);
    return product;
}
} // namespace

int main(int argc, char **argv)
{
    const Options options = parse_options(argc, argv);

    EncryptionParameters parms(scheme_type::bfv);
    parms.set_poly_modulus_degree(options.poly_modulus_degree);
    parms.set_coeff_modulus(CoeffModulus::BFVDefault(options.poly_modulus_degree));
    parms.set_plain_modulus(PlainModulus::Batching(options.poly_modulus_degree, 20));

    SEALContext context(parms);
    if (!context.parameters_set())
    {
        cerr << "Invalid BFV parameters: " << context.parameter_error_message() << '\n';
        return 1;
    }

    KeyGenerator keygen(context);
    SecretKey secret_key = keygen.secret_key();
    PublicKey public_key;
    keygen.create_public_key(public_key);

    Encryptor encryptor(context, public_key);
    Evaluator evaluator(context);
    Decryptor decryptor(context, secret_key);

    if (options.accumulate)
    {
        const size_t pair_count = options.plain_list_size * options.ciphertext_list_size;
        vector<Plaintext> plain_a_list;
        vector<Plaintext> plain_b_list;
        plain_a_list.reserve(options.ciphertext_list_size);
        plain_b_list.reserve(options.plain_list_size);

        for (size_t i = 0; i < options.ciphertext_list_size; ++i)
        {
            plain_a_list.push_back(make_dense_prefix_plaintext(options.a_terms, i));
        }
        for (size_t i = 0; i < options.plain_list_size; ++i)
        {
            plain_b_list.push_back(make_dense_prefix_plaintext(options.b_terms, i + 17));
        }

        vector<Ciphertext> encrypted_list;
        encrypted_list.reserve(options.ciphertext_list_size);
        for (const auto &plain_a_item : plain_a_list)
        {
            Ciphertext encrypted;
            encryptor.encrypt(plain_a_item, encrypted);
            encrypted_list.push_back(move(encrypted));
        }

        vector<uint64_t> expected(options.poly_modulus_degree, 0);
        for (const auto &plain_b_item : plain_b_list)
        {
            for (const auto &plain_a_item : plain_a_list)
            {
                add_expected_product_inplace(
                    plain_a_item, plain_b_item, expected, parms.plain_modulus().value());
            }
        }

        vector<Plaintext> plain_ntt_list = plain_b_list;
        nanoseconds prepared_plain_setup_total{ 0 };
        if (options.ntt_accumulate)
        {
            auto setup_start = steady_clock::now();
            for (auto &plain_ntt : plain_ntt_list)
            {
                evaluator.transform_to_ntt_inplace(plain_ntt, encrypted_list.front().parms_id());
            }
            auto setup_end = steady_clock::now();
            prepared_plain_setup_total = duration_cast<nanoseconds>(setup_end - setup_start);
        }
        const double prepared_plain_setup_us =
            static_cast<double>(prepared_plain_setup_total.count()) / 1'000.0;

        vector<Ciphertext> encrypted_ntt_list = encrypted_list;
        nanoseconds prepared_cipher_setup_total{ 0 };
        if (options.ntt_accumulate)
        {
            auto setup_start = steady_clock::now();
            for (auto &encrypted_ntt : encrypted_ntt_list)
            {
                evaluator.transform_to_ntt_inplace(encrypted_ntt);
            }
            auto setup_end = steady_clock::now();
            prepared_cipher_setup_total = duration_cast<nanoseconds>(setup_end - setup_start);
        }
        const double prepared_cipher_setup_us =
            static_cast<double>(prepared_cipher_setup_total.count()) / 1'000.0;

        cout << fixed << setprecision(3);
        if (options.csv_output)
        {
            cout << "mode,poly_modulus_degree,plain_modulus,a_terms,b_terms,"
                 << "plain_list_size,ciphertext_list_size,pair_count,iterations,trial,"
                 << "prepared_plain_setup_us,prepared_cipher_setup_us,"
                 << "accumulate_total_ms,per_workload_ms,per_pair_us,amortized_per_pair_us\n";
        }
        else
        {
            cout << "BFV multiply_plain accumulation demo\n";
            cout << "mode = " << mode_name(options) << '\n';
            cout << "poly_modulus_degree = " << options.poly_modulus_degree << '\n';
            cout << "plain_modulus = " << parms.plain_modulus().value() << '\n';
            cout << "a_terms = " << options.a_terms << '\n';
            cout << "b_terms = " << options.b_terms << '\n';
            cout << "plain_list_size = " << options.plain_list_size << '\n';
            cout << "ciphertext_list_size = " << options.ciphertext_list_size << '\n';
            cout << "pair_count = " << pair_count << '\n';
            cout << "iterations = " << options.iterations << '\n';
            cout << "trial_count = " << options.trial_count << '\n';
            cout << "prepared_plain_setup_us = " << prepared_plain_setup_us << '\n';
            cout << "prepared_cipher_setup_us = " << prepared_cipher_setup_us << '\n';
        }

        vector<double> accumulate_ms(options.trial_count);
        for (size_t trial = 0; trial < options.trial_count; ++trial)
        {
            nanoseconds accumulate_total{ 0 };
            Ciphertext accumulated_result;

            for (size_t iter_index = 0; iter_index < options.iterations; ++iter_index)
            {
                bool has_sum = false;
                Ciphertext sum;

                auto accumulate_start = steady_clock::now();
                if (options.ntt_accumulate)
                {
                    for (const auto &plain_ntt : plain_ntt_list)
                    {
                        for (const auto &encrypted_ntt : encrypted_ntt_list)
                        {
                            Ciphertext product = multiply_plain_ntt_product(evaluator, encrypted_ntt, plain_ntt);
                            if (!has_sum)
                            {
                                sum = move(product);
                                has_sum = true;
                            }
                            else
                            {
                                evaluator.add_inplace(sum, product);
                            }
                        }
                    }
                    evaluator.transform_from_ntt_inplace(sum);
                }
                else
                {
                    for (const auto &plain_b_item : plain_b_list)
                    {
                        for (const auto &encrypted_item : encrypted_list)
                        {
                            Ciphertext product = encrypted_item;
                            evaluator.multiply_plain_inplace(product, plain_b_item);
                            if (!has_sum)
                            {
                                sum = move(product);
                                has_sum = true;
                            }
                            else
                            {
                                evaluator.add_inplace(sum, product);
                            }
                        }
                    }
                }
                auto accumulate_end = steady_clock::now();
                accumulate_total += duration_cast<nanoseconds>(accumulate_end - accumulate_start);
                accumulated_result = move(sum);
            }

            Plaintext decrypted_result;
            decryptor.decrypt(accumulated_result, decrypted_result);
            for (size_t i = 0; i < expected.size(); ++i)
            {
                const uint64_t actual = decrypted_result.coeff_count() > i ? decrypted_result[i] : 0;
                if (actual != expected[i])
                {
                    cerr << "Unexpected accumulate decrypt result at trial " << trial << ", coeff " << i << '\n';
                    cerr << "expected = " << expected[i] << ", actual = " << actual << '\n';
                    return 1;
                }
            }

            accumulate_ms[trial] = static_cast<double>(accumulate_total.count()) / 1'000'000.0;
            const double per_workload_ms = accumulate_ms[trial] / static_cast<double>(options.iterations);
            const double per_pair_us =
                (per_workload_ms * 1000.0) / static_cast<double>(pair_count);
            const double amortized_per_pair_us =
                (prepared_plain_setup_us + prepared_cipher_setup_us +
                 static_cast<double>(accumulate_total.count()) / 1'000.0) /
                (static_cast<double>(options.iterations) * static_cast<double>(pair_count));

            if (options.csv_output)
            {
                cout << mode_name(options) << ','
                     << options.poly_modulus_degree << ','
                     << parms.plain_modulus().value() << ','
                     << options.a_terms << ','
                     << options.b_terms << ','
                     << options.plain_list_size << ','
                     << options.ciphertext_list_size << ','
                     << pair_count << ','
                     << options.iterations << ','
                     << (trial + 1) << ','
                     << prepared_plain_setup_us << ','
                     << prepared_cipher_setup_us << ','
                     << accumulate_ms[trial] << ','
                     << per_workload_ms << ','
                     << per_pair_us << ','
                     << amortized_per_pair_us << '\n';
            }
            else
            {
                cout << "trial " << (trial + 1) << ": "
                     << "accumulate=" << accumulate_ms[trial] << " ms, "
                     << "per_workload=" << per_workload_ms << " ms, "
                     << "per_pair=" << per_pair_us << " us\n";
            }
        }

        return 0;
    }

    Plaintext plain_a = make_dense_prefix_plaintext(options.a_terms);
    Plaintext plain_b = make_dense_prefix_plaintext(options.b_terms);
    const auto expected =
        expected_prefix_product(plain_a, plain_b, options.poly_modulus_degree, parms.plain_modulus().value());

    Ciphertext encrypted_a;
    encryptor.encrypt(plain_a, encrypted_a);

    Plaintext multiply_plain_operand = plain_b;
    nanoseconds prepared_plain_setup_total{ 0 };
    if (options.prepared_plain_ntt)
    {
        auto prepared_plain_setup_start = steady_clock::now();
        evaluator.transform_to_ntt_inplace(multiply_plain_operand, encrypted_a.parms_id());
        auto prepared_plain_setup_end = steady_clock::now();
        prepared_plain_setup_total =
            duration_cast<nanoseconds>(prepared_plain_setup_end - prepared_plain_setup_start);
    }
    const double prepared_plain_setup_us =
        static_cast<double>(prepared_plain_setup_total.count()) / 1'000.0;

    Ciphertext prepared_encrypted_a = encrypted_a;
    nanoseconds prepared_cipher_setup_total{ 0 };
    if (options.prepared_cipher_ntt)
    {
        auto prepared_cipher_setup_start = steady_clock::now();
        evaluator.transform_to_ntt_inplace(prepared_encrypted_a);
        auto prepared_cipher_setup_end = steady_clock::now();
        prepared_cipher_setup_total =
            duration_cast<nanoseconds>(prepared_cipher_setup_end - prepared_cipher_setup_start);
    }
    const double prepared_cipher_setup_us =
        static_cast<double>(prepared_cipher_setup_total.count()) / 1'000.0;

    vector<double> multiply_plain_ms(options.trial_count);
    cout << fixed << setprecision(3);

    if (options.csv_output)
    {
        cout << "mode,poly_modulus_degree,plain_modulus,a_terms,b_terms,iterations,trial,"
             << "prepared_plain_setup_us,prepared_cipher_setup_us,"
             << "multiply_plain_total_ms,per_op_ms,per_op_us,amortized_per_op_us\n";
    }
    else
    {
        cout << "BFV multiply_plain plaintext-term demo\n";
        cout << "mode = " << mode_name(options) << '\n';
        cout << "poly_modulus_degree = " << options.poly_modulus_degree << '\n';
        cout << "plain_modulus = " << parms.plain_modulus().value() << '\n';
        cout << "a_terms = " << options.a_terms << '\n';
        cout << "b_terms = " << options.b_terms << '\n';
        cout << "iterations = " << options.iterations << '\n';
        cout << "trial_count = " << options.trial_count << '\n';
        cout << "prepared_plain_setup_us = " << prepared_plain_setup_us << '\n';
        cout << "prepared_cipher_setup_us = " << prepared_cipher_setup_us << '\n';
        cout << "A prefix = " << describe_plaintext_prefix(plain_a, 8) << '\n';
        cout << "B prefix = " << describe_plaintext_prefix(plain_b, 8) << '\n';
    }

    for (size_t trial = 0; trial < options.trial_count; ++trial)
    {

        nanoseconds multiply_plain_total{ 0 };
        Ciphertext encrypted_result;

        for (size_t iter = 0; iter < options.iterations; ++iter)
        {
            encrypted_result = options.prepared_cipher_ntt ? prepared_encrypted_a : encrypted_a;
            auto multiply_plain_start = steady_clock::now();
            if (options.prepared_cipher_ntt)
            {
                multiply_plain_prepared_plain_cipher_ntt_inplace(evaluator, encrypted_result, multiply_plain_operand);
            }
            else if (options.prepared_plain_ntt)
            {
                multiply_plain_prepared_ntt_inplace(evaluator, encrypted_result, multiply_plain_operand);
            }
            else
            {
                evaluator.multiply_plain_inplace(encrypted_result, multiply_plain_operand);
            }
            auto multiply_plain_end = steady_clock::now();
            multiply_plain_total += duration_cast<nanoseconds>(multiply_plain_end - multiply_plain_start);
        }

        Plaintext decrypted_result;
        decryptor.decrypt(encrypted_result, decrypted_result);
        for (size_t i = 0; i < expected.size(); ++i)
        {
            const uint64_t actual = decrypted_result.coeff_count() > i ? decrypted_result[i] : 0;
            if (actual != expected[i])
            {
                cerr << "Unexpected decrypt result at trial " << trial << ", coeff " << i << '\n';
                cerr << "expected = " << expected[i] << ", actual = " << actual << '\n';
                return 1;
            }
        }

        multiply_plain_ms[trial] = static_cast<double>(multiply_plain_total.count()) / 1'000'000.0;
        const double per_op_ms = multiply_plain_ms[trial] / static_cast<double>(options.iterations);
        const double per_op_us = per_op_ms * 1000.0;
        const double amortized_per_op_us =
            (prepared_plain_setup_us + prepared_cipher_setup_us +
             static_cast<double>(multiply_plain_total.count()) / 1'000.0) /
            static_cast<double>(options.iterations);


        if (options.csv_output)
        {
            cout << mode_name(options) << ','
                 << options.poly_modulus_degree << ','
                 << parms.plain_modulus().value() << ','
                 << options.a_terms << ','
                 << options.b_terms << ','
                 << options.iterations << ','
                 << (trial + 1) << ','
                 << prepared_plain_setup_us << ','
                 << prepared_cipher_setup_us << ','
                 << multiply_plain_ms[trial] << ','
                 << per_op_ms << ','
                 << per_op_us << ','
                 << amortized_per_op_us << '\n';
        }
        else
        {
            cout << "trial " << (trial + 1) << ": "
                 << "multiply_plain=" << multiply_plain_ms[trial] << " ms, "
                 << "per_op=" << per_op_ms << " ms, "
                 << "amortized_per_op=" << (amortized_per_op_us / 1000.0) << " ms\n";
        }
    }

    double sum = 0.0;
    for (double value : multiply_plain_ms)
    {
        sum += value;
    }
    const double average_ms = sum / static_cast<double>(multiply_plain_ms.size());
    if (!options.csv_output)
    {
        cout << "average timings over " << options.trial_count << " trials:\n";
        cout << "  multiply_plain = " << average_ms << " ms\n";
        cout << "  per_op = " << (average_ms / static_cast<double>(options.iterations)) << " ms\n";
        cout << "all checks passed\n";
    }

    return 0;
}
