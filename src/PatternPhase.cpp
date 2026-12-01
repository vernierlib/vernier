/* 
 * This file is part of the VERNIER Library.
 *
 * Copyright (c) 2018-2023 CNRS, ENSMM, UFC.
 */

#include "PatternPhase.hpp"
#include <opencv2/highgui/highgui.hpp>
#include <opencv2/imgcodecs.hpp>

namespace vernier {

    static void parallelArg(const Eigen::ArrayXXcd& in, Eigen::ArrayXXd& out) {
        out.resize(in.rows(), in.cols());
#pragma omp parallel for
        for (int col = 0; col < in.cols(); col++) {
            out.col(col) = in.col(col).arg();
        }
    }

    PatternPhase::PatternPhase() {
        setSigma(3);
    }

    PatternPhase::PatternPhase(int nRows, int nCols) : PatternPhase() {
        resize(nRows, nCols);
    }

    void PatternPhase::resize(int nRows, int nCols) {
        ASSERT_MSG(nCols > 0 && nRows > 0, "The image is empty.");
        if (nRows != spectrum.rows() || nCols != spectrum.cols()) {
            fft.resize(nRows, nCols, FourierTransform::FORWARD);
            ifft.resize(nRows, nCols, FourierTransform::BACKWARD);
            regressionPlane.resize(nRows, nCols);
            spectrum.resize(nRows, nCols);
            spectrumShifted.resize(nRows, nCols);
            spectrumFiltered1.resize(nRows, nCols);
            spectrumFiltered2.resize(nRows, nCols);
            phase1.resize(nRows, nCols);
            phase2.resize(nRows, nCols);
            unwrappedPhase1.resize(nRows, nCols);
            unwrappedPhase2.resize(nRows, nCols);
            spatial.resize(nRows, nCols);
#ifdef USE_CUDA
            if (cudaEngine) {
                cudaEngine->resize(nRows, nCols);
            }
#endif
        }
    }

    void PatternPhase::compute(const Eigen::ArrayXXd& image) {
        resize(image.rows(), image.cols());
        spatial.setZero();
        spatial.real() = image;
        compute();
    }

    void PatternPhase::compute(const cv::Mat& image) {
        resize(image.rows, image.cols);
        Eigen::ArrayXXd array;
        image2arrayXXd(image, array);
        spatial.setZero();
        spatial.real() = array;
        compute();
    }

    void PatternPhase::compute() {
#ifdef USE_CUDA
        if (backend == Backend::CUDA) {
            computeCuda();
            return;
        }
#endif
        fft.compute(spatial, spectrum);

        shift(spectrum, spectrumShifted);
        spectrumFiltered1 = spectrumShifted;
        spectrumFiltered2 = spectrumShifted;

        if (ringPeakSearch) {
            ringPeaksSearch(mainPeak1, mainPeak2);
        } else {
            // peaksSearch only keeps the lower half, plus the rows its smoothing kernel reaches
            int nRows = spectrumShifted.rows();
            int firstRow = std::max(0, nRows / 2 - smoothingKernelSize / 2);
            Eigen::ArrayXXd magnitude(nRows, spectrumShifted.cols());
#pragma omp parallel for
            for (int col = 0; col < magnitude.cols(); col++) {
                magnitude.col(col).head(firstRow).setZero();
                magnitude.col(col).tail(nRows - firstRow) = spectrumShifted.col(col).tail(nRows - firstRow).abs();
            }
            peaksSearch(magnitude, mainPeak1, mainPeak2);
        }

        // Compute unwrapped phase from peak 1
        applyGaussianFilter(spectrumFiltered1, mainPeak1(1), mainPeak1(0), sigma);

        ifft.compute(spectrumFiltered1, phase1);
        shift(phase1);

        parallelArg(phase1, unwrappedPhase1);
        quartersUnwrapPhase(unwrappedPhase1);

        // Compute unwrapped phase from peak 2
        applyGaussianFilter(spectrumFiltered2, mainPeak2(1), mainPeak2(0), sigma);
        ifft.compute(spectrumFiltered2, phase2);
        shift(phase2);

        parallelArg(phase2, unwrappedPhase2);
        quartersUnwrapPhase(unwrappedPhase2);
    }

    void PatternPhase::peaksSearch(Eigen::ArrayXXd& source, Eigen::Vector3d& mainPeak1, Eigen::Vector3d& mainPeak2) {
        mainPeak1.setConstant(-1);
        mainPeak2.setConstant(-1);

        applyBandPassCut(source, minFrequency, maxFrequency);

        cv::Mat wrapper(source.cols(), source.rows(), CV_64F, source.data());
        cv::GaussianBlur(wrapper, wrapper, cv::Size(smoothingKernelSize, smoothingKernelSize), smoothingKernelSize / 6.0);

        source.block(0, 0, source.rows() /2 , source.cols()) = 0.0;

        int row, col;
        source.maxCoeff(&row, &col);
        double power = source(row, col) / source.cols() / source.rows();
        
        if (power > minPeakPower) {
            mainPeak1.x() = col;
            mainPeak1.y() = row;
            mainPeak1.z() = power;

            double vx = mainPeak1.x() - source.cols() / 2;
            double vy = mainPeak1.y() - source.rows() / 2;
            double distance = std::hypot(vx, vy);
            double centerAngle = std::atan2(vy, vx);
            double widthAngle = 2.0 * std::atan2(3.0 * sigma, distance);
            applyAngularCut(source, centerAngle, widthAngle);

            source.maxCoeff(&row, &col);
            power = source(row, col) / source.cols() / source.rows();
            if (power > minPeakPower) {
                mainPeak2.x() = col;
                mainPeak2.y() = row;
                mainPeak2.z() = power;
                
                if (mainPeak1.x() < mainPeak2.x()) {
                    std::swap(mainPeak1, mainPeak2);
                }
            }
        }
    }

    void PatternPhase::ringPeaksSearch(Eigen::Vector3d& mainPeak1, Eigen::Vector3d& mainPeak2) {
        mainPeak1.setConstant(-1);
        mainPeak2.setConstant(-1);

        const int rows = spatial.rows();
        const int cols = spatial.cols();
        const double shortSide = std::min(rows, cols);

        // Spectrum of the image less its mean, under a Hann window so that the
        // image's borders do not draw a cross through the spectrum.
        const double mean = spatial.real().mean();
        Eigen::ArrayXXcd windowed(rows, cols), windowedSpectrum(rows, cols), windowedShifted(rows, cols);
        for (int col = 0; col < cols; ++col) {
            double hannCol = 0.5 - 0.5 * std::cos(2.0 * PI * (col + 0.5) / cols);
            for (int row = 0; row < rows; ++row) {
                double hannRow = 0.5 - 0.5 * std::cos(2.0 * PI * (row + 0.5) / rows);
                windowed(row, col) = (spatial(row, col).real() - mean) * hannRow * hannCol;
            }
        }
        fft.compute(windowed, windowedSpectrum);
        shift(windowedSpectrum, windowedShifted);
        Eigen::ArrayXXd magnitude = windowedShifted.abs();

        // Signed frequencies (fx along the columns, fy along the rows) to the
        // shifted arrays, wrapping around.
        auto at = [&](const Eigen::ArrayXXd& array, int fx, int fy) {
            int row = ((fy + rows / 2) % rows + rows) % rows;
            int col = ((fx + cols / 2) % cols + cols) % cols;
            return array(row, col);
        };

        // Magnitude summed over each 3x3 neighbourhood, so a carrier spread over
        // a few bins still counts whole.
        Eigen::ArrayXXd smoothed(rows, cols);
        for (int col = 0; col < cols; ++col) {
            for (int row = 0; row < rows; ++row) {
                double sum = 0.0;
                for (int dx = -1; dx <= 1; ++dx) {
                    for (int dy = -1; dy <= 1; ++dy) {
                        sum += at(magnitude, col - cols / 2 + dx, row - rows / 2 + dy);
                    }
                }
                smoothed(row, col) = sum;
            }
        }

        // Radius in cycles per pixel, and rings one bin of the short side wide.
        auto radius = [&](int fx, int fy) {
            return std::hypot((double) fx / cols, (double) fy / rows);
        };
        const int ringCount = (int) (0.75 * shortSide) + 2;
        auto ring = [&](int fx, int fy) {
            return std::min((int) (radius(fx, fy) * shortSide), ringCount - 1);
        };

        // Each bin over the mean of its ring. A ring quieter than the average one is
        // held to the average, so the faintest harmonic of an empty high ring cannot
        // outscore the carrier.
        std::vector<double> ringSum(ringCount, 0.0);
        std::vector<int> ringSize(ringCount, 0);
        for (int col = 0; col < cols; ++col) {
            for (int row = 0; row < rows; ++row) {
                int r = ring(col - cols / 2, row - rows / 2);
                ringSum[r] += smoothed(row, col);
                ringSize[r]++;
            }
        }
        double ringFloor = 0.0;
        for (int r = 0; r < ringCount; ++r) {
            ringSum[r] /= std::max(ringSize[r], 1);
            ringFloor += ringSum[r];
        }
        ringFloor /= ringCount;
        Eigen::ArrayXXd score(rows, cols);
        for (int col = 0; col < cols; ++col) {
            for (int row = 0; row < rows; ++row) {
                double ringMean = std::max(std::max(ringSum[ring(col - cols / 2, row - rows / 2)], ringFloor), 1e-300);
                score(row, col) = smoothed(row, col) / ringMean;
            }
        }

        // The frequencies a carrier may have: above the lowest few bins and below
        // 0.35 cycles per pixel.
        std::vector<std::pair<int, int>> band;
        for (int col = 0; col < cols; ++col) {
            for (int row = 0; row < rows; ++row) {
                int fx = col - cols / 2, fy = row - rows / 2;
                double r = radius(fx, fy);
                if (r >= 6.0 / shortSide && r <= 0.35) {
                    band.push_back({fx, fy});
                }
            }
        }
        const double prominence = 0.2;
        auto strength = [&](std::pair<int, int> f) { return at(smoothed, f.first, f.second); };
        auto scoreOf = [&](std::pair<int, int> f) { return at(score, f.first, f.second); };

        // Local maxima of the band's upper half plane that stand out of their ring,
        // strongest first.
        double topScore = 0.0;
        for (auto f : band) {
            topScore = std::max(topScore, scoreOf(f));
        }
        std::vector<std::pair<int, int>> peaks;
        for (auto f : band) {
            bool upper = f.second > 0 || (f.second == 0 && f.first > 0);
            if (!upper || scoreOf(f) < prominence * topScore) {
                continue;
            }
            bool isMaximum = true;
            for (int dx = -1; dx <= 1 && isMaximum; ++dx) {
                for (int dy = -1; dy <= 1 && isMaximum; ++dy) {
                    if ((dx != 0 || dy != 0) && strength({f.first + dx, f.second + dy}) >= strength(f)) {
                        isMaximum = false;
                    }
                }
            }
            if (isMaximum) {
                peaks.push_back(f);
            }
        }
        std::sort(peaks.begin(), peaks.end(), [&](std::pair<int, int> a, std::pair<int, int> b) {
            return strength(a) > strength(b);
        });

        // The carrier a peak stands for: if the spectrum at three times the peak is
        // more than half as strong, the peak is the code's line at a third of the
        // carrier, and the strongest bin near the triple is taken instead.
        auto lift = [&](std::pair<int, int> first) {
            int tripleX = 3 * first.first, tripleY = 3 * first.second;
            if (std::abs(tripleX) >= cols / 2 || std::abs(tripleY) >= rows / 2) {
                return first;
            }
            int reach = std::max(2, (int) std::lround(0.1 * std::hypot(tripleX, tripleY)));
            std::pair<int, int> strongest = {tripleX, tripleY};
            double strongestValue = 0.0;
            for (int dx = -reach; dx <= reach; ++dx) {
                for (int dy = -reach; dy <= reach; ++dy) {
                    double value = strength({tripleX + dx, tripleY + dy});
                    if (value > strongestValue) {
                        strongestValue = value;
                        strongest = {tripleX + dx, tripleY + dy};
                    }
                }
            }
            double near = 0.0;
            for (int dx = -2; dx <= 2; ++dx) {
                for (int dy = -2; dy <= 2; ++dy) {
                    near = std::max(near, strength({tripleX + dx, tripleY + dy}));
                }
            }
            return near > 0.5 * strength(first) ? strongest : first;
        };

        // The crossing carrier: the strongest peak standing out of its ring at 0.7
        // to 1.4 times the first one's radius and more than 60 degrees from it.
        auto partner = [&](std::pair<int, int> first, std::pair<int, int>& second) {
            double k1x = (double) first.first / cols, k1y = (double) first.second / rows;
            double firstRadius = radius(first.first, first.second);
            std::vector<std::pair<int, int>> candidates;
            double candidatesTop = 0.0;
            for (auto f : band) {
                double kx = (double) f.first / cols, ky = (double) f.second / rows;
                double r = radius(f.first, f.second);
                double cosine = (kx * k1x + ky * k1y) / (r * firstRadius);
                if (r >= 0.7 * firstRadius && r < 1.4 * firstRadius && std::abs(cosine) < 0.5) {
                    candidates.push_back(f);
                    candidatesTop = std::max(candidatesTop, scoreOf(f));
                }
            }
            bool found = false;
            for (auto f : candidates) {
                if (scoreOf(f) >= prominence * candidatesTop && (!found || strength(f) > strength(second))) {
                    second = f;
                    found = true;
                }
            }
            return found;
        };

        // The first peak that has a partner gives the pair, both put back in the
        // upper half plane and stored as peaksSearch stores them.
        for (auto peak : peaks) {
            std::pair<int, int> first = lift(peak), second;
            if (!partner(first, second)) {
                continue;
            }
            auto store = [&](std::pair<int, int> f, Eigen::Vector3d& mainPeak) {
                if (f.second < 0 || (f.second == 0 && f.first < 0)) {
                    f = {-f.first, -f.second};
                }
                int row = f.second + rows / 2, col = f.first + cols / 2;
                mainPeak.x() = col;
                mainPeak.y() = row;
                mainPeak.z() = std::abs(spectrumShifted(row, col)) / cols / rows;
            };
            store(first, mainPeak1);
            store(second, mainPeak2);
            if (mainPeak1.x() < mainPeak2.x()) {
                std::swap(mainPeak1, mainPeak2);
            }
            return;
        }
    }

    void PatternPhase::computePhaseGradients(int& betaSign, int& gammaSign) {

        // Direction 1
        int sideOffset = regressionPlane.getColOffset();
        Eigen::ArrayXXd phaseCropped = unwrappedPhase1.block(sideOffset, sideOffset, unwrappedPhase1.rows() - 2 * sideOffset, unwrappedPhase1.cols() - 2 * sideOffset);

        cv::Mat phase1img(phaseCropped.rows(), phaseCropped.cols(), CV_64FC1, phaseCropped.data());
        cv::Mat phaseResult(phase1img.rows, phase1img.cols, CV_64FC1);

        PhasePlane plane1 = getPlane1();
        double a = plane1.getA();
        double b = plane1.getB();

        cv::Mat phaseDerived(phase1img.rows - 1, phase1img.cols - 1, CV_64FC1);
        cv::Mat sobelX, sobelY;

        for (int i = 0; i < phase1img.rows - 1; i++) {
            for (int j = 0; j < phase1img.cols - 1; j++) {
                double dXdU = -(phaseCropped(i + 1, j) - phaseCropped(i, j)) * a / (pow(a, 2) + pow(b, 2));
                double dYdU = (phaseCropped(i, j + 1) - phaseCropped(i, j)) * b / (pow(a, 2) + pow(b, 2));
                phaseDerived.at<double>(i, j) = dXdU + dYdU;
            }
        }

        cv::Sobel(phaseDerived, sobelX, CV_64F, 1, 0);
        double mean = cv::mean(sobelX)[0];
        betaSign = (mean > 0) - (mean < 0);

        //cv::normalize(phaseDerived, phaseDerived, 1, 0, cv::NORM_MINMAX);
        //cv::imshow("phase 1 derived", phaseDerived);

        // Direction 2
        phaseCropped = unwrappedPhase2.block(sideOffset, sideOffset, unwrappedPhase2.rows() - 2 * sideOffset, unwrappedPhase2.cols() - 2 * sideOffset);
        cv::Mat phase2img(phaseCropped.rows(), phaseCropped.cols(), CV_64FC1, phaseCropped.data());
        cv::Mat phase2HSV;
        cv::Mat phase2BGR;
        cv::normalize(phase2img, phase2img, 255, 0, cv::NORM_MINMAX);
        phase2img.convertTo(phase2BGR, CV_8UC3);
        cv::cvtColor(phase2BGR, phase2BGR, cv::COLOR_GRAY2BGR);

        PhasePlane plane2 = getPlane1();
        a = plane2.getA();
        b = plane2.getB();

        //cv::applyColorMap(phase2BGR, phase2HSV, cv::COLORMAP_VIRIDIS);
        //cv::line(phase2HSV, cv::Point(phase2HSV.cols / 4, phase2HSV.rows / 2), cv::Point(3 * phase2HSV.cols / 4, phase2HSV.rows / 2), cv::Scalar(255, 255, 255), 1);
        //cv::line(phase2HSV, cv::Point(phase2HSV.cols / 2, phase2HSV.rows / 4), cv::Point(phase2HSV.cols / 2, 3 * phase2HSV.rows / 4), cv::Scalar(255, 255, 255), 1);
        //cv::arrowedLine(phase2HSV, cv::Point(phase2HSV.cols / 2, phase2HSV.rows / 2), cv::Point(3 * phase2HSV.cols / 4, phase2HSV.rows / 2), cv::Scalar(255, 255, 255), 3);
        //cv::arrowedLine(phase2HSV, cv::Point(phase2HSV.cols / 2, phase2HSV.rows / 2), cv::Point(phase2HSV.cols / 2, 3 * phase2HSV.rows / 4), cv::Scalar(255, 255, 255), 3);
        //cv::arrowedLine(phase2HSV, cv::Point(phase2HSV.cols / 2, phase2HSV.rows / 2), cv::Point(phase2HSV.cols / 2 + 30.0 / a, phase2HSV.rows / 2 + 30.0 / b), cv::Scalar(0, 0, 255), 3);
        //cv::arrowedLine(phase2HSV, cv::Point(phase2HSV.cols / 2, phase2HSV.rows / 2), cv::Point(phase2HSV.cols / 2 - 30.0 / b, phase2HSV.rows / 2 + 30.0 / a), cv::Scalar(0, 0, 255), 3);
        //cv::imshow("phase 2", phase2HSV);
        //cv::imwrite("D:/Nextcloud2/classic3Dpatterns/analysis_scripts/perspectivePhaseEvolution/phaseMap.png", phase2HSV);

        for (int i = 0; i < phase2img.rows - 1; i++) {
            for (int j = 0; j < phase2img.cols - 1; j++) {
                double dXdV = -(phaseCropped(i + 1, j) - phaseCropped(i, j)) * a / (pow(a, 2) + pow(b, 2));
                double dYdV = (phaseCropped(i, j + 1) - phaseCropped(i, j)) * b / (pow(a, 2) + pow(b, 2));
                phaseDerived.at<double>(i, j) = dXdV + dYdV;
            }
        }

        cv::Sobel(phaseDerived, sobelY, CV_64F, 0, 1);
        double mean2 = cv::mean(sobelY)[0];

        gammaSign = (mean2 > 0) - (mean2 < 0);
    }

    void PatternPhase::showControlImages() {
        cv::imshow("Found peaks (red = direction 1, green = direction 2)", getPeaksImage());
        cv::moveWindow("Found peaks (red = direction 1, green = direction 2)", 0, 0);
        cv::imshow("Phase fringes (red = direction 1, green = direction 2)", getFringesImage());
        cv::moveWindow("Phase fringes (red = direction 1, green = direction 2)", getNCols(), 0);
    }

    cv::Mat PatternPhase::getPeaksImage() {
        int offsetMin = 10.0;
        double max = spectrumShifted.block(spectrumShifted.rows() / 2 - offsetMin / 2, spectrumShifted.cols() / 2 - offsetMin / 2, offsetMin, offsetMin).abs().maxCoeff();
        spectrumShifted.block(spectrumShifted.rows() / 2 - offsetMin / 2, spectrumShifted.cols() / 2 - offsetMin / 2, offsetMin, offsetMin) /= max;

        cv::Mat image;
        array2image8UC4(spectrumShifted, image);

        cv::ellipse(image, cv::Point2d(spectrumShifted.cols() / 2, spectrumShifted.rows() / 2), cv::Size(minFrequency, minFrequency), 0, 0, 360, cv::Scalar(255, 0, 0, 128));
        cv::ellipse(image, cv::Point2d(spectrumShifted.cols() / 2, spectrumShifted.rows() / 2), cv::Size(maxFrequency, maxFrequency), 0, 0, 360, cv::Scalar(255, 0, 0, 128));

        cv::line(image, cv::Point(image.cols / 2, image.rows / 2), cv::Point(mainPeak1.x(), mainPeak1.y()), cv::Scalar(0, 0, 255, 128));
        cv::line(image, cv::Point(image.cols / 2, image.rows / 2), cv::Point(mainPeak2.x(), mainPeak2.y()), cv::Scalar(0, 255, 0, 128));

        double radius = 3 * sigma;
        if (radius < 1.0) {
            radius = 1.0;
        }
        cv::ellipse(image, cv::Point(mainPeak1.x(), mainPeak1.y()), cv::Size(radius, radius), 0, 0, 360, cv::Scalar(0, 0, 255, 128));
        cv::ellipse(image, cv::Point(mainPeak2.x(), mainPeak2.y()), cv::Size(radius, radius), 0, 0, 360, cv::Scalar(0, 255, 0, 128));

        return image;
    }

    cv::Mat PatternPhase::getFringesImage() {
        cv::Mat image;
        array2image8UC4(spatial, image);

        for (int row = 0; row < image.rows; ++row) {
            uchar *dst = image.ptr<uchar>(row);
            for (int col = 0; col < image.cols; ++col) {
                uchar intensity = (uchar) (40 * std::pow((cos(std::arg(phase1(row, col))) + 1), 2));
                uchar red = dst[4 * col + 2];
                if (intensity > red)
                    dst[4 * col + 2] = intensity;

                intensity = (uchar) (40 * std::pow((cos(std::abs(std::arg(phase2(row, col)))) + 1), 2));
                uchar green = dst[4 * col + 1];
                if (intensity > green)
                    dst[4 * col + 1] = (uchar) intensity;
            }
        }

        cv::rectangle(image, cv::Rect(regressionPlane.getColOffset(), regressionPlane.getRowOffset(), regressionPlane.getNColsCropped(), regressionPlane.getNRowsCropped()), cv::Scalar(255, 0, 0));

        int cx = image.cols / 2;
        int cy = image.rows / 2;
        //        cv::line(image, cv::Point(0, cy), cv::Point(image.cols, cy), cv::Scalar(255, 0, 0));
        //        cv::line(image, cv::Point(cx, 0), cv::Point(cx, image.rows), cv::Scalar(255, 0, 0));
        cv::line(image, cv::Point(cx - 20, cy), cv::Point(cx + 20, cy), cv::Scalar(255, 0, 0));
        cv::line(image, cv::Point(cx, cy - 20), cv::Point(cx, cy + 20), cv::Scalar(255, 0, 0));

        return image;
    }

    bool PatternPhase::peaksFound() {
        return (mainPeak1.z() > minPeakPower && mainPeak2.z() > minPeakPower);
    }

    Eigen::Vector3d PatternPhase::getPeak1() {
        return mainPeak1;
    }

    Eigen::Vector3d PatternPhase::getPeak2() {
        return mainPeak2;
    }

    void PatternPhase::setBackend(Backend backend) {
        requireBackendAvailable(backend);
#ifdef USE_CUDA
        if (backend == Backend::CUDA) {
            if (!cudaEngine) {
                cudaEngine.reset(new CudaPhaseEngine());
            }
            // The engine can only be sized once the image size is known; if the
            // backend is chosen before the first compute(), resize() does it.
            if (spectrum.rows() > 0 && spectrum.cols() > 0) {
                cudaEngine->resize(spectrum.rows(), spectrum.cols());
            }
        }
#endif
        this->backend = backend;
    }

    Backend PatternPhase::getBackend() const {
        return backend;
    }

#ifdef USE_CUDA
    void PatternPhase::computeCuda() {
        double p1[3], p2[3];
        // The engine runs the whole data-parallel pipeline on the GPU and writes the
        // wrapped phases (arg) into unwrappedPhase1/2; the sequential unwrap stays here.
        cudaEngine->compute(spatial.data(), sigma, minPeakPower, minFrequency, maxFrequency,
                smoothingKernelSize,
                spectrumShifted.data(), phase1.data(), phase2.data(),
                unwrappedPhase1.data(), unwrappedPhase2.data(), p1, p2);

        mainPeak1 << p1[0], p1[1], p1[2];
        mainPeak2 << p2[0], p2[1], p2[2];

        quartersUnwrapPhase(unwrappedPhase1);
        quartersUnwrapPhase(unwrappedPhase2);
    }
#endif

    cv::Mat PatternPhase::getImage() {
        cv::Mat image;
        array2image8UC4(spatial, image);
        return image;
    }

    Eigen::ArrayXXcd & PatternPhase::getSpectrum() {
        return spectrumShifted;
    }

    Eigen::ArrayXXcd & PatternPhase::getSpectrumPeak1() {
        return spectrumFiltered1;
    }

    Eigen::ArrayXXcd & PatternPhase::getSpectrumPeak2() {
        return spectrumFiltered2;
    }

    Eigen::ArrayXXd & PatternPhase::getUnwrappedPhase1() {
        return unwrappedPhase1;
    }

    Eigen::ArrayXXd & PatternPhase::getUnwrappedPhase2() {
        return unwrappedPhase2;
    }

    Eigen::ArrayXXd PatternPhase::getPhase1() {
        return phase1.arg();
    }

    Eigen::ArrayXXd PatternPhase::getPhase2() {
        return phase2.arg();
    }

    PhasePlane PatternPhase::getPlane1() {
        PhasePlane plane1;
        plane1 = regressionPlane.compute(unwrappedPhase1);
        return plane1;
    }

    PhasePlane PatternPhase::getPlane2() {
        PhasePlane plane2;
        plane2 = regressionPlane.compute(unwrappedPhase2);
        return plane2;
    }

    void PatternPhase::setCropFactor(double cropFactor) {
        regressionPlane.setCropFactor(cropFactor);
    }

    void PatternPhase::setSigma(double sigma) {
        this->sigma = sigma;
    }

    double PatternPhase::getSigma() {
        return sigma;
    }

    double PatternPhase::getMaxFrequency() {
        return maxFrequency;
    }

    void PatternPhase::setMaxFrequency(double maxFrequency) {
        this->maxFrequency = maxFrequency;
    }

    double PatternPhase::getMinFrequency() {
        return minFrequency;
    }

    void PatternPhase::setMinFrequency(double minFrequency) {
        this->minFrequency = minFrequency;
    }

    double PatternPhase::getMinPeakPower() {
        return minPeakPower;
    }

    void PatternPhase::setMinPeakPower(double minPeakPower) {
        this->minPeakPower = minPeakPower;
    }
    
    int PatternPhase::getSmoothingKernelSize() {
            return smoothingKernelSize;
    }

    void PatternPhase::setSmoothingKernelSize(int smoothingKernelSize) {
            this->smoothingKernelSize = smoothingKernelSize;
    }

    bool PatternPhase::getRingPeakSearch() {
        return ringPeakSearch;
    }

    void PatternPhase::setRingPeakSearch(bool ringPeakSearch) {
        this->ringPeakSearch = ringPeakSearch;
    }

    int PatternPhase::getNRows() {
        return spectrum.rows();
    }

    int PatternPhase::getNCols() {
        return spectrum.cols();
    }

    void PatternPhase::rotate90() {
        std::swap(unwrappedPhase1, unwrappedPhase2);
        unwrappedPhase1 *= -1.0;
    }

    void PatternPhase::rotate180() {
        unwrappedPhase1 *= -1.0;
        unwrappedPhase2 *= -1.0;
    }

    void PatternPhase::rotate270() {
        std::swap(unwrappedPhase1, unwrappedPhase2);
        unwrappedPhase2 *= -1.0;
    }

}
