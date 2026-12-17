#include "../Source/SpectrumMath.h"
#include <iostream>
#include <vector>
#include <cstdlib>
int main(int argc,char**argv){if(argc!=5)return 2;int n=std::atoi(argv[1]);double sr=std::atof(argv[2]),lo=std::atof(argv[3]),hi=std::atof(argv[4]);std::vector<float> x(n/2+1);std::cin.read(reinterpret_cast<char*>(x.data()),x.size()*sizeof(float));if(!std::cin)return 3;std::cout.precision(16);std::cout<<spectrum_math::bandPeakPower(x.data(),n,sr,lo,hi)<<' '<<spectrum_math::peakToRmsPower(1.0);}
