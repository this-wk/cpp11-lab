#include <string>
#include <vector>
#include <iostream>

void HeavyComputation()
{
    std::vector<std::string> vec;
    for(int i=0;i<5000000;i++)
    {
        std::string s = "Performance_Testing_string_copy_is_extremely_slow_if_not_careful_or_optimized";
        vec.push_back(s);
    }
}

int main()
{
    std::cout << "开始高负载计算。。。"<< std::endl;
    HeavyComputation();
    std::cout << "计算完成" << std::endl;
    return 0;
}