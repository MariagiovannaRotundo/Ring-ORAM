#include <iostream>
#include <algorithm>
#include <random>
#include <fstream>
#include <cstddef>
#include <cstdio>
#include <utility>
#include <string>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/err.h>

#define KEY_SIZE 16  // AES-128
#define IV_RANDOM_SIZE 4  // 96-bit IV consigliato per GCM
#define IV_COUNTER_SIZE 8
#define TAG_SIZE 16

#pragma once

class Encryption {

    private: 

        uint64_t encrypt_counter;
        // uint64_t decrypt_counter;
        // uint64_t data_len;

        EVP_CIPHER_CTX* enc_ctx;
        EVP_CIPHER_CTX* dec_ctx;

        std::vector<unsigned char> key;
        std::vector<unsigned char> iv;
        std::vector<unsigned char> tag;

        std::vector<unsigned char> plaintext;
        std::vector<unsigned char> ciphertext;
        
        std::vector<unsigned char> ivs;
        std::vector<unsigned char> tags;


        static void handleOpenSSLError(const char* msg) {
            std::cerr << msg << std::endl;
            ERR_print_errors_fp(stderr);
            std::exit(EXIT_FAILURE);
        }

        static void checkOpenSSL(int ok, const char* msg) {
            if (ok != 1) {
                handleOpenSSLError(msg);
            }
        }


    public:

    
        Encryption(){

            enc_ctx = EVP_CIPHER_CTX_new();
            dec_ctx = EVP_CIPHER_CTX_new();

            if (enc_ctx == nullptr || dec_ctx == nullptr) {
                handleOpenSSLError("EVP_CIPHER_CTX_new failed");
            }

            //CREATION OF A RANDOM KEY
            key.resize(KEY_SIZE);
            checkOpenSSL(RAND_bytes(key.data(), KEY_SIZE), "RAND_bytes failed for key");

            iv.resize(IV_RANDOM_SIZE + IV_COUNTER_SIZE);
            tag.resize(TAG_SIZE);

            
        }

        //counter is a statring value for the counter we use as part of the IVs
        void initialize(uint64_t counter, uint64_t number_nodes, uint64_t Z, uint64_t S){

            this->encrypt_counter = counter;
            // this->decrypt_counter = counter;
            // this->data_len = data_len;

            // plaintext.resize(data_len);
            // ciphertext.resize(data_len);

            ivs.resize((IV_RANDOM_SIZE + IV_COUNTER_SIZE)* number_nodes * (Z+S+1)); //*2 because we separately encrypt the min of the bucket from its content
            tags.resize(TAG_SIZE * number_nodes * (Z+S+1)); //*2 because we separately encrypt the min of the bucket from its content

            std::cout<<"size needed to store ivs and tags (in bytes) "<< (IV_RANDOM_SIZE + IV_COUNTER_SIZE + TAG_SIZE)* number_nodes * (Z+S+1)<<std::endl;
        }



        //index node is the index of the bucket we are encrypting among all the buckets (index in BFS order)
        //index node must keep into account that we separately encode the min from the rest of the bucket
        void encrypt_data(std::string & plain_data, std::string & encrypted_data, uint64_t index_node, uint64_t data_len){

            // std::cout<<"ENCRYPTION index node "<<index_node<<std::endl;

            plaintext.resize(data_len);
            ciphertext.resize(data_len);

            if (plain_data.size() != data_len){
                std::cout<<"data_len "<<data_len<<" plain_data.size() "<<plain_data.size()<<std::endl;
                throw std::runtime_error("Non matching lengths during encryption");
            }

            std::memcpy(plaintext.data(), plain_data.data(), data_len);

            //FILL THE IV
            checkOpenSSL(RAND_bytes(iv.data(), IV_RANDOM_SIZE), "RAND_bytes failed for IV random part");
            static_assert(IV_COUNTER_SIZE == sizeof(uint64_t));
            std::memcpy(iv.data() + static_cast<size_t>(IV_RANDOM_SIZE), &encrypt_counter, IV_COUNTER_SIZE);

            checkOpenSSL(EVP_CIPHER_CTX_reset(enc_ctx), "EVP_CIPHER_CTX_reset failed during encryption");
            checkOpenSSL(EVP_EncryptInit_ex(enc_ctx, EVP_aes_128_gcm(), nullptr, nullptr, nullptr),"EVP_EncryptInit_ex failed");

            checkOpenSSL(EVP_CIPHER_CTX_ctrl(enc_ctx, EVP_CTRL_AEAD_SET_IVLEN, IV_RANDOM_SIZE + IV_COUNTER_SIZE, nullptr),"EVP_CTRL_AEAD_SET_IVLEN failed");
            checkOpenSSL(EVP_EncryptInit_ex(enc_ctx, nullptr, nullptr, key.data(), iv.data()),"EVP_EncryptInit_ex key/iv failed");

            int out_len_enc1 = 0;

            checkOpenSSL(EVP_EncryptUpdate(enc_ctx, ciphertext.data(), &out_len_enc1, plaintext.data(), data_len),"EVP_EncryptUpdate failed");

            int out_len_enc2 = 0;

            checkOpenSSL(EVP_EncryptFinal_ex(enc_ctx, ciphertext.data() + out_len_enc1, &out_len_enc2), "EVP_EncryptFinal_ex failed");

            if (out_len_enc1 + out_len_enc2 != data_len) {
                std::cerr << "Unexpected ciphertext length in GCM." << std::endl;
                exit(EXIT_FAILURE);
            }


            checkOpenSSL(EVP_CIPHER_CTX_ctrl(enc_ctx, EVP_CTRL_AEAD_GET_TAG, TAG_SIZE, tag.data()),"EVP_CTRL_AEAD_GET_TAG failed");


            //STORE THE RANDOM VALUE USED IN THE FIRST PART OF THE IV
            std::memcpy(ivs.data() + static_cast<size_t>(index_node)*(IV_RANDOM_SIZE + IV_COUNTER_SIZE), iv.data(), IV_RANDOM_SIZE + IV_COUNTER_SIZE);
            std::memcpy(tags.data() + static_cast<size_t>(index_node)*TAG_SIZE, tag.data(), TAG_SIZE);

            //convert the ciphertext in string  
            encrypted_data.assign(reinterpret_cast<char*>(ciphertext.data()),ciphertext.size());
            // std::string encrypted_result(ciphertext.begin(), ciphertext.end());
            // encrypted_data = encrypted_result;

            // if(index_node ==2 ){
            //     std::cout<<"ENCRYPTION index node is 2. IV "<<std::endl;//<<iv.data()
            //     for(int i=0; i<IV_RANDOM_SIZE + IV_COUNTER_SIZE; i++){
            //         std::cout<<(unsigned int)iv[i]<<"  ";
            //     }
            //     std::cout<<std::endl;
            //     std::cout<<"index node is 2. tag "<<std::endl;//<<tag.data()
            //     for(int i=0; i<TAG_SIZE; i++){
            //         std::cout<<(unsigned int)tag[i]<<"  ";
            //     }
            //     std::cout<<std::endl;

            //     std::cout<<"ciphertext size"<<std::endl;
            //     for(int i=0; i<encrypted_data.size(); i++){
            //         std::cout<<(int)(unsigned char)encrypted_data[i]<<"  ";
            //     }
            //     std::cout<<"\n"<<std::endl;
            // }

            ++encrypt_counter;
        }



        //LOGIC MUST BE IMPLEMENTED!!!
        void decrypt_data(std::string & encrypted_data, std::string & plain_data, uint64_t index_node, uint64_t data_len){
            
            // std::cout<<"DECRYPTION index node "<<index_node<<std::endl;

            plaintext.resize(data_len);
            ciphertext.resize(data_len);

            if (encrypted_data.size() != data_len)
                throw std::runtime_error("Non matching lengths during decryption");

            std::memcpy(ciphertext.data(), encrypted_data.data(), data_len);


            //RECONSTRUCT THE IV
            static_assert(IV_COUNTER_SIZE == sizeof(uint64_t));
            // unsigned char* iv = ivs.data() + static_cast<size_t>(index_node)* (IV_RANDOM_SIZE + IV_COUNTER_SIZE);
            std::memcpy(iv.data(), ivs.data() + static_cast<size_t>(index_node) * (IV_RANDOM_SIZE + IV_COUNTER_SIZE), IV_RANDOM_SIZE + IV_COUNTER_SIZE);
            // std::memcpy(iv.data(), ivs.data() + static_cast<size_t>(index_node)* (IV_RANDOM_SIZE + IV_COUNTER_SIZE), IV_RANDOM_SIZE + IV_COUNTER_SIZE);
            // std::memcpy(iv.data() + static_cast<size_t>(IV_RANDOM_SIZE), &decrypt_counter, IV_COUNTER_SIZE);

            //GET THE TAG
            // unsigned char* tag = tags.data() + static_cast<size_t>(index_node) * TAG_SIZE;
            std::memcpy(tag.data(), tags.data() + static_cast<size_t>(index_node) * TAG_SIZE, TAG_SIZE);

            checkOpenSSL(EVP_CIPHER_CTX_reset(dec_ctx), "EVP_CIPHER_CTX_reset failed during decryption");
            checkOpenSSL(EVP_DecryptInit_ex(dec_ctx, EVP_aes_128_gcm(), nullptr, nullptr, nullptr), "EVP_DecryptInit_ex failed");

            checkOpenSSL(EVP_CIPHER_CTX_ctrl(dec_ctx, EVP_CTRL_AEAD_SET_IVLEN, IV_RANDOM_SIZE + IV_COUNTER_SIZE, nullptr),"EVP_CTRL_AEAD_SET_IVLEN failed");
            checkOpenSSL(EVP_DecryptInit_ex(dec_ctx, nullptr, nullptr, key.data(), iv.data()),"EVP_DecryptInit_ex key/iv failed");

            int out_len_dec1 = 0;

            checkOpenSSL(EVP_DecryptUpdate(dec_ctx, plaintext.data(), &out_len_dec1, ciphertext.data(), data_len), "EVP_DecryptUpdate failed");
            // tag before EVP_DecryptFinal_ex.
            checkOpenSSL(EVP_CIPHER_CTX_ctrl(dec_ctx, EVP_CTRL_AEAD_SET_TAG, TAG_SIZE, tag.data()),"EVP_CTRL_AEAD_SET_TAG failed");

            int out_len_dec2 = 0;

            int ret = EVP_DecryptFinal_ex(dec_ctx, plaintext.data() + out_len_dec1, &out_len_dec2);

            // if(index_node ==2 ){
            //     std::cout<<"DECRYPTION index node is 2. IV "<<std::endl; //<<iv.data()
            //     for(int i=0; i<IV_RANDOM_SIZE + IV_COUNTER_SIZE; i++){
            //         std::cout<<(unsigned int)iv[i]<<"  ";
            //     }
            //     std::cout<<std::endl;
            //     std::cout<<"index node is 2. tag "<<std::endl; //<<tag.data()
            //     for(int i=0; i<TAG_SIZE; i++){
            //         std::cout<<(unsigned int)tag[i]<<"  ";
            //     }
            //     std::cout<<std::endl;

            //     std::cout<<"ciphertext "<<std::endl;
            //     for(int i=0; i<encrypted_data.size(); i++){
            //         std::cout<<(int)(unsigned char)encrypted_data[i]<<"  ";
            //     }
            //     std::cout<<"\n"<<std::endl;
            // }

            if (ret <= 0) {
                std::cout << "Decryption failed: invalid authentication tag. index node "<<index_node << std::endl;
                EVP_CIPHER_CTX_free(enc_ctx);
                EVP_CIPHER_CTX_free(dec_ctx);
                throw std::runtime_error("Authentication failed");
            }

            if (out_len_dec1 + out_len_dec2 != data_len) {
                std::cerr << "Unexpected plaintext length after decryption." << std::endl;
                EVP_CIPHER_CTX_free(enc_ctx);
                EVP_CIPHER_CTX_free(dec_ctx);
                throw std::runtime_error("decryption failed");
            }

            plain_data.assign(reinterpret_cast<char*>(plaintext.data()), plaintext.size());

        }


        void re_encrypt_data(std::string & plain_data, std::string & encrypted_data, uint64_t index_node, uint64_t data_len){

            // std::cout<<"RE-ENCRYPTION index node "<<index_node<<std::endl;

            plaintext.resize(data_len);
            ciphertext.resize(data_len);

            if (plain_data.size() != data_len){
                std::cout<<"data_len "<<data_len<<" plain_data.size() "<<plain_data.size()<<std::endl;
                throw std::runtime_error("Non matching lengths during encryption");
            }

            std::memcpy(plaintext.data(), plain_data.data(), data_len);

            //FILL THE IV
            std::memcpy(iv.data(), ivs.data() + static_cast<size_t>(index_node)*(IV_RANDOM_SIZE + IV_COUNTER_SIZE), IV_RANDOM_SIZE + IV_COUNTER_SIZE);
            // checkOpenSSL(RAND_bytes(iv.data(), IV_RANDOM_SIZE), "RAND_bytes failed for IV random part");
            // static_assert(IV_COUNTER_SIZE == sizeof(uint64_t));
            // std::memcpy(iv.data() + static_cast<size_t>(IV_RANDOM_SIZE), &encrypt_counter, IV_COUNTER_SIZE);

            checkOpenSSL(EVP_CIPHER_CTX_reset(enc_ctx), "EVP_CIPHER_CTX_reset failed during encryption");
            checkOpenSSL(EVP_EncryptInit_ex(enc_ctx, EVP_aes_128_gcm(), nullptr, nullptr, nullptr),"EVP_EncryptInit_ex failed");

            checkOpenSSL(EVP_CIPHER_CTX_ctrl(enc_ctx, EVP_CTRL_AEAD_SET_IVLEN, IV_RANDOM_SIZE + IV_COUNTER_SIZE, nullptr),"EVP_CTRL_AEAD_SET_IVLEN failed");
            checkOpenSSL(EVP_EncryptInit_ex(enc_ctx, nullptr, nullptr, key.data(), iv.data()),"EVP_EncryptInit_ex key/iv failed");

            int out_len_enc1 = 0;

            checkOpenSSL(EVP_EncryptUpdate(enc_ctx, ciphertext.data(), &out_len_enc1, plaintext.data(), data_len),"EVP_EncryptUpdate failed");

            int out_len_enc2 = 0;

            checkOpenSSL(EVP_EncryptFinal_ex(enc_ctx, ciphertext.data() + out_len_enc1, &out_len_enc2), "EVP_EncryptFinal_ex failed");

            if (out_len_enc1 + out_len_enc2 != data_len) {
                std::cerr << "Unexpected ciphertext length in GCM." << std::endl;
                exit(EXIT_FAILURE);
            }


            checkOpenSSL(EVP_CIPHER_CTX_ctrl(enc_ctx, EVP_CTRL_AEAD_GET_TAG, TAG_SIZE, tag.data()),"EVP_CTRL_AEAD_GET_TAG failed");


            //STORE THE RANDOM VALUE USED IN THE FIRST PART OF THE IV
            // std::memcpy(ivs.data() + static_cast<size_t>(index_node)*(IV_RANDOM_SIZE + IV_COUNTER_SIZE), iv.data(), IV_RANDOM_SIZE + IV_COUNTER_SIZE);
            // std::memcpy(tags.data() + static_cast<size_t>(index_node)*TAG_SIZE, tag.data(), TAG_SIZE);

            //convert the ciphertext in string  
            encrypted_data.assign(reinterpret_cast<char*>(ciphertext.data()),ciphertext.size());
            // std::string encrypted_result(ciphertext.begin(), ciphertext.end());
            // encrypted_data = encrypted_result;

            // if(index_node ==2 ){
            //     std::cout<<"ENCRYPTION index node is 2. IV "<<std::endl;//<<iv.data()
            //     for(int i=0; i<IV_RANDOM_SIZE + IV_COUNTER_SIZE; i++){
            //         std::cout<<(unsigned int)iv[i]<<"  ";
            //     }
            //     std::cout<<std::endl;
            //     std::cout<<"index node is 2. tag "<<std::endl;//<<tag.data()
            //     for(int i=0; i<TAG_SIZE; i++){
            //         std::cout<<(unsigned int)tag[i]<<"  ";
            //     }
            //     std::cout<<std::endl;

            //     std::cout<<"ciphertext size"<<std::endl;
            //     for(int i=0; i<encrypted_data.size(); i++){
            //         std::cout<<(int)(unsigned char)encrypted_data[i]<<"  ";
            //     }
            //     std::cout<<"\n"<<std::endl;
            // }

            // ++encrypt_counter;
        }


        void store_state(std::string & filename){            

            std::ofstream out(filename, std::ios::binary);

            if (!out.is_open()){
                std::cerr << "ERROR: Unable to open the state file." << std::endl;
                exit(0);
            }

            out.write(reinterpret_cast<char*>(&encrypt_counter), 8);
            out.write(reinterpret_cast<const char*>(key.data()), KEY_SIZE);
            out.write(reinterpret_cast<const char*>(ivs.data()), ivs.size());
            out.write(reinterpret_cast<const char*>(tags.data()), tags.size());

            if (!out){
                std::cerr << "ERROR: Failed to write the state file." << std::endl;
                exit(EXIT_FAILURE);
            }

            out.close();
        }


        void load_state(std::string& filename){

            std::ifstream in(filename, std::ios::binary);

            if (!in.is_open()){
                std::cerr << "ERROR: Unable to open the state file." << std::endl;
                exit(0);
            }

            in.read(reinterpret_cast<char*>(&encrypt_counter), 8);
            in.read(reinterpret_cast<char*>(key.data()), KEY_SIZE);
            in.read(reinterpret_cast<char*>(ivs.data()), ivs.size());
            in.read(reinterpret_cast<char*>(tags.data()), tags.size());

            if (!in){
                std::cerr << "ERROR: Failed to read the state file or the file is corrupted." << std::endl;
                exit(EXIT_FAILURE);
            }

            in.close();
        }

};

