#pragma once
#include "process_io.h"
#include <filesystem>
#include <set>
#include <tuple>
namespace Batch {
struct OutputBlocked { const wchar_t* message; };
using FileKey=std::tuple<DWORD,DWORD,DWORD>;
inline FileKey outputKey(const std::wstring& path){
    Handle file(CreateFileW(path.c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                            nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr));
    if(!file){
        if(GetLastError()==ERROR_FILE_NOT_FOUND)return {};
        throw OutputBlocked{L"无法确认文件身份，请检查文件夹和访问权限。"};
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if(!GetFileInformationByHandle(file.get(),&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)
        ||(!info.nFileIndexLow&&!info.nFileIndexHigh))
        throw OutputBlocked{L"目标名称被占用或无法安全识别文件，请更换位置。"};
    return {info.dwVolumeSerialNumber,info.nFileIndexHigh,info.nFileIndexLow};
}
inline std::wstring resolvedFolder(const std::wstring& path){
    Handle dir(CreateFileW(path.c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                          nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr));
    std::wstring value(32768,0);
    auto n=dir?GetFinalPathNameByHandleW(dir.get(),value.data(),DWORD(value.size()),VOLUME_NAME_DOS):0;
    if(!n||n>=value.size())throw OutputBlocked{L"无法确认文件夹位置，请重新选择。"};
    value.resize(n);
    if(value.back()!=L'\\')value+=L'\\';
    return value;
}
struct OutputTarget {std::wstring path;FileKey key;};
class OutputPlan {
    std::wstring folder_,resolved_,cache_;
    std::set<FileKey> inputs_;
    void checkFolder()const{
        auto now=resolvedFolder(folder_);
        if(now!=resolved_||(!cache_.empty()&&_wcsnicmp(now.c_str(),cache_.c_str(),cache_.size())==0))
            throw OutputBlocked{L"不能保存到程序缓存目录或已变更的文件夹，请另选位置。"};
    }
public:
    std::vector<OutputTarget> targets;
    size_t conflicts=0,protectedCount=0;
    OutputPlan(const std::wstring& folder,const std::wstring& cache,const std::vector<std::wstring>& inputs)
        :folder_(folder),resolved_(resolvedFolder(folder)){
        if(GetFileAttributesW(cache.c_str())!=INVALID_FILE_ATTRIBUTES)cache_=resolvedFolder(cache);
        else if(GetLastError()!=ERROR_FILE_NOT_FOUND)throw OutputBlocked{L"无法检查缓存位置。"};
        checkFolder();
        for(const auto& path:inputs){
            if(path.empty())continue;
            if(GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES){
                DWORD code=GetLastError();
                if(code==ERROR_FILE_NOT_FOUND||code==ERROR_PATH_NOT_FOUND)continue;
                throw OutputBlocked{L"无法核对原图身份，请检查权限后重试。"};
            }
            inputs_.insert(outputKey(path));
        }
    }
    void add(const std::wstring& leaf){
        if(leaf.empty()||leaf.find_first_of(L"\\/:")!=std::wstring::npos)throw OutputBlocked{L"文件名无效。"};
        auto path=(std::filesystem::path(folder_)/leaf).wstring();
        auto key=outputKey(path);
        if(key!=FileKey{}){++conflicts;if(inputs_.count(key))++protectedCount;}
        targets.push_back({std::move(path),key});
    }
    void renameConflicts(){
        for(auto& target:targets)if(target.key!=FileKey{}){
            auto base=target.path.substr(0,target.path.size()-4);
            for(unsigned i=1;;++i){
                if(i>10000)throw OutputBlocked{L"同名文件过多，请另选目录。"};
                auto candidate=base+L" ("+std::to_wstring(i)+L").png";
                if(outputKey(candidate)==FileKey{}){target={std::move(candidate),{}};break;}
            }
        }
        conflicts=protectedCount=0;
    }
    bool commit(size_t i,const std::wstring& part)const{
        checkFolder();
        const auto& target=targets.at(i);
        if(protectedCount||outputKey(target.path)!=target.key)
            throw OutputBlocked{L"目标是原图或文件已变更，已停止写入。"};
        return MoveFileExW(part.c_str(),target.path.c_str(),MOVEFILE_WRITE_THROUGH|
                          (target.key==FileKey{}?0:MOVEFILE_REPLACE_EXISTING))!=FALSE;
    }
};
}
