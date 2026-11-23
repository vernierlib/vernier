/* 
 * This file is part of the VERNIER Library.
 *
 * Copyright (c) 2018-2023 CNRS, ENSMM, UFC.
 */

#include "MegarenaThumbnail.hpp"
#include <iomanip>
#include <opencv2/highgui/highgui.hpp>

namespace vernier {

    MegarenaThumbnail::MegarenaThumbnail() {
    }

    int MegarenaThumbnail::getLength(PhasePlane plane, int nRows, int nCols) {
        double stripesValues[4] = {plane.getC(), plane.getA() * nCols + plane.getC(), plane.getB() * nRows + plane.getC(), plane.getA() * nCols + plane.getB() * nRows + plane.getC()};
        double nMin = *std::min_element(stripesValues, stripesValues + 4);
        nMin = nMin / (2 * PI);
        double nMax = *std::max_element(stripesValues, stripesValues + 4);
        nMax = nMax / (2 * PI);

        return std::abs(floor(nMax)) + std::abs(floor(nMin)) + 1;
    }

    void MegarenaThumbnail::resize(int length1, int length2) {
        this->length1 = length1;
        this->length2 = length2;

        numberWhiteDots = Eigen::ArrayXXd::Zero(length1, length2);
        cumulWhiteDots = Eigen::ArrayXXd::Zero(length1, length2);
        numberBackgroundDots = Eigen::ArrayXXd::Zero(length1, length2);
        cumulBackgroundDots = Eigen::ArrayXXd::Zero(length1, length2);

        sequence1 = Eigen::VectorXd::Zero(length1);
        sequence2 = Eigen::VectorXd::Zero(length2);
    }

    namespace {

        struct CodeLayout {
            int codingRow, codingCol, missingRow, missingCol;

            CodeLayout transposed() const {
                return {codingCol, codingRow, missingCol, missingRow};
            }
        };

        struct DotSums {
            double coding = 0.0, codingCount = 0.0;
            double background = 0.0, backgroundCount = 0.0;
            double reference = 0.0, referenceCount = 0.0;

            void add(const DotSums& other) {
                coding += other.coding;
                codingCount += other.codingCount;
                background += other.background;
                backgroundCount += other.backgroundCount;
                reference += other.reference;
                referenceCount += other.referenceCount;
            }

            bool complete() const {
                return codingCount > 0 && backgroundCount > 0 && referenceCount > 0;
            }

            double codingMean() const {
                return coding / codingCount;
            }

            double backgroundMean() const {
                return background / backgroundCount;
            }

            double referenceMean() const {
                return reference / referenceCount;
            }

            int bit() const {
                return std::abs(codingMean() - backgroundMean()) < std::abs(referenceMean() - codingMean()) ? -1 : 1;
            }
        };

        struct AxisCode {
            Eigen::VectorXd sequence;
            Eigen::ArrayXXd intensity;
            double quality;
        };

        AxisCode readCodingRows(const Eigen::ArrayXXd& numberWhite, const Eigen::ArrayXXd& cumulWhite, const Eigen::ArrayXXd& numberBackground, const Eigen::ArrayXXd& cumulBackground, CodeLayout layout) {
            int rows = numberWhite.rows();
            int cols = numberWhite.cols();

            // A coding cell is compared with its background and with the sure dots above and below it
            auto cellSums = [&](int row, int col) {
                DotSums sums;
                sums.coding = cumulWhite(row, col);
                sums.codingCount = numberWhite(row, col);
                sums.background = cumulBackground(row, col);
                sums.backgroundCount = numberBackground(row, col);
                for (int neighbour : {row - 1, row + 1}) {
                    bool inside = neighbour >= 0 && neighbour < rows;
                    bool missing = neighbour % 3 == layout.missingRow && col % 3 == layout.missingCol;
                    if (inside && !missing) {
                        sums.reference += cumulWhite(neighbour, col);
                        sums.referenceCount += numberWhite(neighbour, col);
                    }
                }
                return sums;
            };

            AxisCode code;
            code.sequence = Eigen::VectorXd::Zero(rows);
            code.intensity = Eigen::ArrayXXd::Zero(rows, 3);
            int votes = 0;
            int agreeing = 0;

            for (int row = layout.codingRow; row < rows; row += 3) {
                std::vector<DotSums> cells;
                for (int col = 0; col < cols; col++) {
                    if (col % 3 != layout.codingCol) {
                        cells.push_back(cellSums(row, col));
                    }
                }

                DotSums rowSums;
                for (const DotSums& cell : cells) {
                    rowSums.add(cell);
                }
                if (!rowSums.complete()) {
                    continue;
                }
                code.sequence(row) = rowSums.bit();
                code.intensity.row(row) << rowSums.codingMean(), rowSums.backgroundMean(), rowSums.referenceMean();

                for (const DotSums& cell : cells) {
                    if (cell.complete()) {
                        votes++;
                        agreeing += cell.bit() == code.sequence(row);
                    }
                }
            }

            code.quality = votes > 0 ? 2.0 * agreeing / votes - 1.0 : 0.0;
            return code;
        }
    }

    void MegarenaThumbnail::getCodeSequence() {
        CodeLayout layout = {(int) codeOrientation(0), (int) codeOrientation(1), (int) codeOrientation(2), (int) codeOrientation(3)};

        AxisCode code1 = readCodingRows(numberWhiteDots, cumulWhiteDots, numberBackgroundDots, cumulBackgroundDots, layout);
        sequence1 = code1.sequence;
        codeIntensity1 = code1.intensity;
        quality1 = code1.quality;

        AxisCode code2 = readCodingRows(numberWhiteDots.transpose(), cumulWhiteDots.transpose(), numberBackgroundDots.transpose(), cumulBackgroundDots.transpose(), layout.transposed());
        sequence2 = code2.sequence;
        codeIntensity2 = code2.intensity;
        quality2 = code2.quality;
    }

    double MegarenaThumbnail::getQuality1() {
        return quality1;
    }

    double MegarenaThumbnail::getQuality2() {
        return quality2;
    }

    void MegarenaThumbnail::compute(Eigen::ArrayXXd& phase1, Eigen::ArrayXXd& phase2, const Eigen::ArrayXXd& patternArray) {
        computeThumbnail(phase1, phase2, patternArray, PI / 4.0);

        cell.getGlobalCell(numberWhiteDots, cumulWhiteDots);
        codeOrientation = cell.getCodeOrientation();
        getCodeSequence();

        int coding1 = codeOrientation(0);
        int coding2 = codeOrientation(1);
        int missing1 = codeOrientation(2);
        int missing2 = codeOrientation(3);
        MSB1 = (missing1 + 1) % 3 == coding1;
        MSB2 = (missing2 + 1) % 3 == coding2;
    }

    void MegarenaThumbnail::computeThumbnail(Eigen::ArrayXXd& phase1, Eigen::ArrayXXd& phase2, const Eigen::ArrayXXd& patternArray, double deltaPhase) {
        //this method is used in intern to save space and time

#pragma omp parallel for
        for (int col = 0; col < patternArray.cols(); col++) {
            for (int row = 0; row < patternArray.rows(); row++) {
                double phaseCol = phase1(row, col);
                double phaseRow = phase2(row, col);

                int phaseIteration1 = round(phaseCol / (2.0 * PI)) + length1 / 2;
                int phaseIteration2 = round(phaseRow / (2.0 * PI)) + length2 / 2;

                if (phaseIteration1 < cumulBackgroundDots.rows() && phaseIteration2 < cumulBackgroundDots.cols() && phaseIteration1 >= 0 && phaseIteration2 >= 0) {
                    if ((std::abs(std::fmod(phaseCol, 2 * PI)) <= deltaPhase || std::abs(std::fmod(phaseCol, 2 * PI)) >= 2 * PI - deltaPhase) 
                        && (std::abs(std::fmod(phaseRow, 2 * PI)) <= deltaPhase || std::abs(std::fmod(phaseRow, 2 * PI)) >= 2 * PI - deltaPhase)) {
                        
                        numberWhiteDots(phaseIteration1, phaseIteration2) += 1;
                        cumulWhiteDots(phaseIteration1, phaseIteration2) += patternArray(row, col);
                    } else if ((std::abs(std::fmod(phaseCol, 2 * PI)) >= PI - deltaPhase && std::abs(std::fmod(phaseCol, 2 * PI)) <= PI + deltaPhase) || (std::abs(std::fmod(phaseRow, 2 * PI)) >= PI - deltaPhase && std::abs(std::fmod(phaseRow, 2 * PI)) <= PI + deltaPhase)) {
                        numberBackgroundDots(phaseIteration1, phaseIteration2) += 1;
                        cumulBackgroundDots(phaseIteration1, phaseIteration2) += patternArray(row, col);
                    }
                }
            }
        }
    }

    void MegarenaThumbnail::computeThumbnailTotal(PhasePlane plane1, PhasePlane plane2, const Eigen::ArrayXXd& patternArray, double deltaPhase) {
        //this method is used in intern to save space and time


        Eigen::Vector3d tempPlane1Coeff(plane1.getA() * 2.0, plane1.getB() * 2.0, plane1.getC() * 2.0);
        Eigen::Vector3d tempPlane2Coeff(plane2.getA() * 2.0, plane2.getB() * 2.0, plane2.getC() * 2.0);

        PhasePlane tempPlane1(tempPlane1Coeff);
        PhasePlane tempPlane2(tempPlane2Coeff);


#pragma omp parallel for
        for (int col = 0; col < patternArray.cols(); col++) {
            for (int row = 0; row < patternArray.rows(); row++) {
                //double phaseCol = plane1.getPhase(row, col);
                //double phaseRow = plane2.getPhase(row, col);
                double phaseCol = tempPlane1.getPhase(row - patternArray.rows() / 2, col - patternArray.cols() / 2);
                double phaseRow = tempPlane2.getPhase(row - patternArray.rows() / 2, col - patternArray.cols() / 2);

                int phaseIteration1 = round(phaseCol / (2.0 * PI)) + length1 / 2;
                int phaseIteration2 = round(phaseRow / (2.0 * PI)) + length2 / 2;

                if (phaseIteration1 < cumulBackgroundDots.rows() && phaseIteration2 < cumulBackgroundDots.cols() && phaseIteration1 >= 0 && phaseIteration2 >= 0) {
                    if ((std::abs(std::fmod(phaseCol, 2 * PI)) <= deltaPhase || std::abs(std::fmod(phaseCol, 2 * PI)) >= 2 * PI - deltaPhase) && (std::abs(std::fmod(phaseRow, 2 * PI)) <= deltaPhase || std::abs(std::fmod(phaseRow, 2 * PI)) >= 2 * PI - deltaPhase)) {
                        numberWhiteDots(phaseIteration1, phaseIteration2) += 1;
                        cumulWhiteDots(phaseIteration1, phaseIteration2) += patternArray(row, col);
                    } else if ((std::abs(std::fmod(phaseCol, 2 * PI)) >= PI - deltaPhase && std::abs(std::fmod(phaseCol, 2 * PI)) <= PI + deltaPhase) || (std::abs(std::fmod(phaseRow, 2 * PI)) >= PI - deltaPhase && std::abs(std::fmod(phaseRow, 2 * PI)) <= PI + deltaPhase)) {
                        numberBackgroundDots(phaseIteration1, phaseIteration2) += 1;
                        cumulBackgroundDots(phaseIteration1, phaseIteration2) += patternArray(row, col);
                    }
                }
            }
        }
    }

    void MegarenaThumbnail::drawCodeDetection(cv::Mat& image) {
        cv::transpose(image, image);
        cv::Mat imageCode(image.rows + 200, image.cols + 200, CV_32FC1);
        image.convertTo(image, CV_32FC1);
        image.copyTo(imageCode(cv::Rect(0, 200, image.cols, image.rows)));

        image.convertTo(image, CV_32FC3);
        imageCode.convertTo(imageCode, CV_32FC3);
        cv::Mat imageCodeRGB(imageCode.rows, imageCode.cols, CV_32FC3);

        cv::cvtColor(imageCode, imageCodeRGB, cv::COLOR_GRAY2BGR);

        cv::namedWindow("coding Comparison", cv::WINDOW_FREERATIO);

        int period = 15;

        for (int i = 3; i < codeIntensity1.rows() - 3; i++) {
            cv::rectangle(imageCodeRGB, cv::Point(image.cols, (i - 3) * period + 200 - 2), cv::Point(image.cols + codeIntensity1(i, 0) * 150, (i - 3) * period + 10 + 200 + 2), cv::Scalar(1, 0, 0), cv::FILLED);
            cv::rectangle(imageCodeRGB, cv::Point(image.cols, (i - 3) * period + 2 + 200), cv::Point(image.cols + codeIntensity1(i, 2) * 150, (i - 3) * period + 8 + 200), cv::Scalar(0, 0, 1), cv::FILLED);
            cv::rectangle(imageCodeRGB, cv::Point(image.cols, (i - 3) * period + 1 + 200), cv::Point(image.cols + codeIntensity1(i, 1) * 150, (i - 3) * period + 9 + 200), cv::Scalar(0, 1, 0), cv::FILLED);
        }

        for (int i = 3; i < codeIntensity2.rows() - 3; i++) {
            cv::rectangle(imageCodeRGB, cv::Point((i - 3) * period - 2, 200), cv::Point((i - 3) * period + 10 + 2, 200 - codeIntensity2(i, 0) * 150), cv::Scalar(1, 0, 0), cv::FILLED);
            cv::rectangle(imageCodeRGB, cv::Point((i - 3) * period + 2, 200), cv::Point((i - 3) * period + 8, 200 - codeIntensity2(i, 2) * 150), cv::Scalar(0, 0, 1), cv::FILLED);
            cv::rectangle(imageCodeRGB, cv::Point((i - 3) * period + 1, 200), cv::Point((i - 3) * period + 9, 200 - codeIntensity2(i, 1) * 150), cv::Scalar(0, 1, 0), cv::FILLED);
        }

        cv::imshow("coding Comparison", imageCodeRGB);
    }

    double MegarenaThumbnail::computeSTD2(Eigen::ArrayXXd image) {
        removeNanFromArray(image);
        double mean = image.mean();

        double sum = 0;

        for (int i = 0; i < image.rows(); i++) {
            for (int j = 0; j < image.cols(); j++) {
                sum += pow(image(i, j) - mean, 2);
            }
        }

        return sum / ((double) (image.rows() * image.cols()));
    }

    cv::Mat MegarenaThumbnail::getMeanDotsImage(int rectWidth) {
        //----------------------------------------------------------------------
        // feedback sur l'intensit� des points
        //----------------------------------------------------------------------
        Eigen::ArrayXXd meanWhiteDots = cumulWhiteDots / numberWhiteDots;
        Eigen::ArrayXXd meanBackgroundDots = cumulBackgroundDots / numberBackgroundDots;

        cv::Mat thumbnailImg(meanWhiteDots.cols() * rectWidth, meanWhiteDots.rows() * rectWidth, CV_64FC4);


        //        cv::Mat  thumbnailImg=array2image(cumulWhiteDots);
        //        cv::resize(thumbnailImg, thumbnailImg, cv::Size(meanWhiteDots.rows() * rectWidth, meanWhiteDots.cols() * rectWidth));

        for (int col = 0; col < meanWhiteDots.cols(); col++) {
            for (int row = 0; row < meanWhiteDots.rows(); row++) {
                int xPos = row * rectWidth; // transposition
                int yPos = col * rectWidth;
                //double colorDot = meanWhiteDots(row, col);
                double colorDot = meanWhiteDots(row, col) - meanBackgroundDots(row, col);
                //                if (meanWhiteDots(row, col)>meanBackgroundDots(row, col)) {
                //                    colorDot = 1;
                //                } else {
                //                    colorDot = 0;
                //                }



                // double colorDot = numberWhiteDots(row, col)/(numberWhiteDots(row, col)+numberBackgroundDots(row, col));



                cv::Scalar cvColorDot = cv::Scalar(colorDot, colorDot, colorDot);
                cv::rectangle(thumbnailImg, cv::Point2d(xPos, yPos), cv::Point2d(xPos + rectWidth, yPos + rectWidth), cvColorDot, cv::FILLED);
            }
        }

        //cv::normalize(thumbnailImg, thumbnailImg, 1, 0, cv::NORM_MINMAX);

        return thumbnailImg;
    }

    void MegarenaThumbnail::guiMeanDots(cv::Mat& thumbnailImg) {
        //----------------------------------------------------------------------
        // feedback sur l'intensit� des points
        //----------------------------------------------------------------------
        Eigen::ArrayXXd meanWhiteDots = cumulWhiteDots / numberWhiteDots;
        //meanWhiteDots = meanWhiteDots/256;

        int rectWidth = 10;
        int depth = 1;

        cv::resize(thumbnailImg, thumbnailImg, cv::Size(meanWhiteDots.rows() * rectWidth, meanWhiteDots.cols() * rectWidth));

        for (int i = 0; i < meanWhiteDots.cols(); i++) {
            for (int j = 0; j < meanWhiteDots.rows(); j++) {
                int xPos = i * rectWidth;

                int yPos = j * rectWidth;

                double colorDot = meanWhiteDots(j, i);
                cv::Scalar cvColorDot = cv::Scalar(colorDot, colorDot, colorDot);
                cv::rectangle(thumbnailImg, cv::Point2d(xPos, yPos), cv::Point2d(xPos + rectWidth, yPos + rectWidth), cvColorDot / depth, cv::FILLED);
            }
        }

        cv::normalize(thumbnailImg, thumbnailImg, 1, 0, cv::NORM_MINMAX);

        //cv::imshow("thumbnail mean white dots", thumbnailImg);
        //---------------------------------------------------------------------
    }

    Eigen::ArrayXXd MegarenaThumbnail::getMeanDots() {
        //----------------------------------------------------------------------
        // feedback sur l'intensit� des points
        //----------------------------------------------------------------------
        Eigen::ArrayXXd meanWhiteDots = cumulWhiteDots / numberWhiteDots;
        //meanWhiteDots = meanWhiteDots/256;

        int rectWidth = 10;
        int depth = 1;

        cv::Mat thumbnailImg = cv::Mat(meanWhiteDots.rows() * rectWidth, meanWhiteDots.cols() * rectWidth, CV_64F);

        for (int i = 0; i < meanWhiteDots.cols(); i++) {
            for (int j = 0; j < meanWhiteDots.rows(); j++) {
                int xPos = i * rectWidth;

                int yPos = j * rectWidth;

                double colorDot = meanWhiteDots(j, i);
                cv::Scalar cvColorDot = cv::Scalar(colorDot, colorDot, colorDot);
                cv::rectangle(thumbnailImg, cv::Point2d(xPos, yPos), cv::Point2d(xPos + rectWidth, yPos + rectWidth), cvColorDot / depth, cv::FILLED);
            }
        }

        cv::normalize(thumbnailImg, thumbnailImg, 1, 0, cv::NORM_MINMAX);

        //cv::imshow("thumbnail mean white dots", thumbnailImg);
        Eigen::ArrayXXd imageArray;
        Eigen::MatrixXd imageMatrix;

        cv::cv2eigen(thumbnailImg, imageMatrix);
        imageArray = imageMatrix.array();

        return imageArray;
        //---------------------------------------------------------------------
    }

    void MegarenaThumbnail::drawThumbnailDetection(cv::Mat& thumbnailImg) {
        //----------------------------------------------------------------------
        // feedback sur l'intensit� des points
        //----------------------------------------------------------------------
        Eigen::ArrayXXd meanWhiteDots = cumulWhiteDots / numberWhiteDots;
        //meanWhiteDots = meanWhiteDots / 256;

        int rectWidth = 10;

        cv::resize(thumbnailImg, thumbnailImg, cv::Size(meanWhiteDots.rows() * rectWidth + 200, meanWhiteDots.cols() * rectWidth + 200));
        thumbnailImg.setTo(cv::Scalar(0, 0, 0));

        int depth = 4096;

        //cv::Mat thumbnailImg = cv::Mat(meanWhiteDots.rows() * rectWidth+200, meanWhiteDots.cols() * rectWidth+200, CV_64FC3);

        for (int i = 0; i < meanWhiteDots.cols(); i++) {
            for (int j = 0; j < meanWhiteDots.rows(); j++) {
                int xPos = i * rectWidth;

                int yPos = j * rectWidth;

                double colorDot = meanWhiteDots(j, i) / depth;
                cv::Scalar cvColorDot = cv::Scalar(colorDot, colorDot, colorDot);
                cv::rectangle(thumbnailImg, cv::Point2d(xPos, yPos + 200), cv::Point2d(xPos + rectWidth, yPos + rectWidth + 200), cvColorDot, cv::FILLED);
            }
        }

        cv::Mat text = cv::Mat(cv::Size(meanWhiteDots.rows() * rectWidth, 200), CV_64FC3);
        cv::Mat text2 = cv::Mat(cv::Size(200, meanWhiteDots.rows() * rectWidth), CV_64FC3);

        depth = 1;

        for (int i = 3; i < codeIntensity1.rows() - 3; i++) {
            if (codeIntensity1(i) < 4096) {
                cv::rectangle(thumbnailImg, cv::Point(thumbnailImg.cols - 200, 200 + (i - 0.75) * rectWidth), cv::Point(thumbnailImg.cols - 200 + (codeIntensity1(i, 2) / depth) * 150, 200 + (i + 1.75) * rectWidth), cv::Scalar(0, 1, 1), cv::FILLED);
                cv::rectangle(thumbnailImg, cv::Point(thumbnailImg.cols - 200, 200 + (i - 0.75) * rectWidth), cv::Point(thumbnailImg.cols - 200 + (codeIntensity1(i, 2) / depth) * 150, 200 + (i + 1.75) * rectWidth), cv::Scalar(1, 1, 1), 1);
                cv::rectangle(thumbnailImg, cv::Point(thumbnailImg.cols - 200, 200 + (i - 0.75) * rectWidth), cv::Point(thumbnailImg.cols - 200 + (codeIntensity1(i, 1) / depth) * 150, 200 + (i + 1.75) * rectWidth), cv::Scalar(0.25, 0.25, 0.25), cv::FILLED);
                cv::rectangle(thumbnailImg, cv::Point(thumbnailImg.cols - 200, 200 + (i - 0.75) * rectWidth), cv::Point(thumbnailImg.cols - 200 + (codeIntensity1(i, 1) / depth) * 150, 200 + (i + 1.75) * rectWidth), cv::Scalar(1, 1, 1), 1);
                cv::rectangle(thumbnailImg, cv::Point(thumbnailImg.cols - 200, 200 + i * rectWidth), cv::Point(thumbnailImg.cols - 200 + (codeIntensity1(i, 0) / depth) * 150, 200 + (i + 1) * rectWidth), cv::Scalar(1, 0, 1), cv::FILLED);
                if (sequence1(i) != 0) {
                    //if (trueSequence1(i / 3) == 0) {
                    //	//cv::putText(text, "0", cv::Point(i * rectWidth - 5, 50), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(0, 1, 0), 2);
                    //	if (trueSequence1(i / 3) == sequence1(i) + 1) {
                    //		cv::putText(text, "0", cv::Point(i * rectWidth - 5, 70), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(0, 1, 0), 2);
                    //	}
                    //	else {
                    //		cv::putText(text, to_string((int)(sequence1(i))), cv::Point(i * rectWidth - 5, 70), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(0, 0, 1), 2);
                    //	}
                    //}
                    //else {
                    //	//cv::putText(text, "1", cv::Point(i * rectWidth - 5, 50), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(0, 1, 0), 2);
                    //	if (trueSequence1(i / 3) == sequence1(i)) {
                    //		cv::putText(text, to_string((int)(sequence1(i))), cv::Point(i * rectWidth - 5, 70), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(0, 1, 0), 2);
                    //	}
                    //	else {
                    //		cv::putText(text, "0", cv::Point(i * rectWidth - 5, 70), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(0, 0, 1), 2);
                    //	}
                    //}

                    if (sequence1(i) == 1) {
                        cv::putText(text, to_string((int) (sequence1(i))), cv::Point(i * rectWidth - 5, 50), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(1, 1, 1), 2);
                    } else {
                        cv::putText(text, "0", cv::Point(i * rectWidth - 5, 50), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(1, 1, 1), 2);
                    }
                }
            }
        }
        for (int i = 1; i < codeIntensity2.rows() - 2; i++) {
            if (codeIntensity2(i) < 4096) {
                cv::rectangle(thumbnailImg, cv::Point((i - 0.75) * rectWidth, 200), cv::Point((i + 1.75) * rectWidth, 200 - (codeIntensity2(i, 2) / depth) * 150), cv::Scalar(0, 1, 1), cv::FILLED);
                cv::rectangle(thumbnailImg, cv::Point((i - 0.75) * rectWidth, 200), cv::Point((i + 1.75) * rectWidth, 200 - (codeIntensity2(i, 2) / depth) * 150), cv::Scalar(1, 1, 1), 1);
                cv::rectangle(thumbnailImg, cv::Point((i - 0.75) * rectWidth, 200), cv::Point((i + 1.75) * rectWidth, 200 - (codeIntensity2(i, 1) / depth) * 150), cv::Scalar(0.25, 0.25, 0.25), cv::FILLED);
                cv::rectangle(thumbnailImg, cv::Point((i - 0.75) * rectWidth, 200), cv::Point((i + 1.75) * rectWidth, 200 - (codeIntensity2(i, 1) / depth) * 150), cv::Scalar(1, 1, 1), 1);
                cv::rectangle(thumbnailImg, cv::Point(i * rectWidth, 200), cv::Point((i + 1) * rectWidth, 200 - (codeIntensity2(i, 0) / depth) * 150), cv::Scalar(1, 1, 0), cv::FILLED);
                if (sequence2(i) != 0) {
                    //if (trueSequence2(i / 3) == 0) {
                    //	//cv::putText(thumbnailImg, "0", cv::Point(i * rectWidth - 5, 50), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(0, 1, 0), 2);
                    //	if (trueSequence2(i / 3) == sequence2(i) + 1) {
                    //		cv::putText(thumbnailImg, "0", cv::Point(i * rectWidth - 5, 70), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(0, 1, 0), 2);
                    //	}
                    //	else {
                    //		cv::putText(thumbnailImg, to_string((int)(sequence2(i))), cv::Point(i * rectWidth - 5, 70), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(0, 0, 1), 2);
                    //	}
                    //}
                    //else {
                    //	//cv::putText(thumbnailImg, "1", cv::Point(i * rectWidth - 5, 50), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(0, 1, 0), 2);
                    //	if (trueSequence2(i / 3) == sequence2(i)) {
                    //		cv::putText(thumbnailImg, to_string((int)(sequence2(i))), cv::Point(i * rectWidth - 5, 70), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(0, 1, 0), 2);
                    //	}
                    //	else {
                    //		cv::putText(thumbnailImg, "0", cv::Point(i * rectWidth - 5, 70), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(0, 0, 1), 2);
                    //	}
                    //}

                    if (sequence2(i) == 1) {
                        cv::putText(thumbnailImg, to_string((int) (sequence2(i))), cv::Point(i * rectWidth - 5, 50), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(1, 1, 1), 2);
                    } else {
                        cv::putText(thumbnailImg, "0", cv::Point(i * rectWidth - 5, 50), cv::FONT_HERSHEY_COMPLEX, 0.5, cv::Scalar(1, 1, 1), 2);
                    }
                }
            }
        }

        cv::Mat M = cv::getRotationMatrix2D(cv::Point(text.rows / 2, text.rows / 2), -90, 1);
        //cv::Mat M2 = (cv::Mat_<double>(2, 3) << 1, 0, 67.5, 0, 1, -200);
        cv::warpAffine(text, text2, M, cv::Size(text2.cols, text2.rows));
        //cv::warpAffine(text, text, M2, cv::Size(text.cols, text.rows));

        thumbnailImg(cv::Rect(thumbnailImg.cols - text2.cols, 200, text2.cols, text2.rows)) += text2;

        //text2.copyTo(thumbnailImg(cv::Rect(thumbnailImg.cols - text2.cols, 200,text2.cols,text2.rows)));

        //cv::normalize(thumbnailImg, thumbnailImg, 1, 0, cv::NORM_MINMAX);

        //---------------------------------------------------------------------
    }

    void MegarenaThumbnail::showSequences(cv::Mat& sequencesBiDir) {
        double margin = 1;
        double marge = 1;
        int rectWidth = 5;

        cv::resize(sequencesBiDir, sequencesBiDir, cv::Size(sequence2.rows() * (rectWidth + marge), sequence1.rows() * (rectWidth + marge)));

        for (int i = 0; i < sequence1.rows(); i++) {
            for (int j = 0; j < sequence2.rows(); j++) {
                int xPos = i * (rectWidth + margin);

                int yPos = j * (rectWidth + margin);

                if (sequence1(i) == 0 && sequence2(j) == 0) {
                    cv::rectangle(sequencesBiDir, cv::Point2d(xPos + marge, yPos + marge), cv::Point2d(xPos + rectWidth - marge, yPos + rectWidth - marge), cv::Scalar(1, 1, 1), cv::FILLED);
                }

                if (sequence1(i) == 1 && sequence2(j) == 1) {
                    cv::rectangle(sequencesBiDir, cv::Point2d(xPos + marge, yPos + marge), cv::Point2d(xPos + rectWidth - marge, yPos + rectWidth - marge), cv::Scalar(1, 1, 1), cv::FILLED);
                }

                if (sequence1(i) == 1 && sequence2(j) == 0) {
                    cv::rectangle(sequencesBiDir, cv::Point2d(xPos + marge, yPos + marge), cv::Point2d(xPos + rectWidth - marge, yPos + rectWidth - marge), cv::Scalar(1, 1, 1), cv::FILLED);
                }

                if (sequence1(i) == 0 && sequence2(j) == 1) {
                    cv::rectangle(sequencesBiDir, cv::Point2d(xPos + marge, yPos + marge), cv::Point2d(xPos + rectWidth - marge, yPos + rectWidth - marge), cv::Scalar(1, 1, 1), cv::FILLED);
                }

                if (i % 3 == codeOrientation(2) && j % 3 == codeOrientation(3)) {
                    cv::rectangle(sequencesBiDir, cv::Point2d(xPos + marge, yPos + marge), cv::Point2d(xPos + rectWidth - marge, yPos + rectWidth - marge), cv::Scalar(0, 0, 0), cv::FILLED);
                }

                if (i % 3 == 0) {
                    cv::line(sequencesBiDir, cv::Point(xPos + marge / 2, 0), cv::Point(xPos + marge / 2, sequence1.rows() * (rectWidth + marge)), cv::Scalar(0, 0, 255), 1);
                }

                if (j % 3 == 0) {
                    cv::line(sequencesBiDir, cv::Point(0, yPos + marge / 2), cv::Point(sequence1.rows() * (rectWidth + marge), yPos + marge / 2), cv::Scalar(0, 0, 255), 1);
                }
            }
        }

        cv::imshow("sequence bi dir thumbnail", sequencesBiDir);
    }

    void MegarenaThumbnail::showDisplayCode() {
        int coding1 = codeOrientation(0);
        int coding2 = codeOrientation(1);
        int missing1 = codeOrientation(2);
        int missing2 = codeOrientation(3);

        cv::Mat codeOrientationImg = cv::Mat(300, 300, CV_64FC3);
        cv::rectangle(codeOrientationImg, cv::Point(0, 0), cv::Point(300, 300), cv::Scalar(1, 0, 0), cv::FILLED);
        cv::rectangle(codeOrientationImg, cv::Point(coding1 * 100, 0), cv::Point(coding1 * 100 + 100, 300), cv::Scalar(0, 1, 0), cv::FILLED);
        cv::rectangle(codeOrientationImg, cv::Point(0, coding2 * 100), cv::Point(300, coding2 * 100 + 100), cv::Scalar(0, 1, 0), cv::FILLED);
        cv::rectangle(codeOrientationImg, cv::Point(missing1 * 100, missing2 * 100), cv::Point(missing1 * 100 + 100, missing2 * 100 + 100), cv::Scalar(0, 0, 0), cv::FILLED);
        cv::imshow("coding cell", codeOrientationImg);
    }

    void MegarenaThumbnail::showCodeDirection() {
        cv::Mat codeDirection = cv::Mat(300, 300, CV_64FC3);
        if (MSB1 == 1 && MSB2 == 1) {
            cv::line(codeDirection, cv::Point(150, 150), cv::Point(50, 50), cv::Scalar(0, 255, 0), 4);
            cv::line(codeDirection, cv::Point(50, 50), cv::Point(55, 50), cv::Scalar(0, 255, 0), 4);
            cv::line(codeDirection, cv::Point(50, 50), cv::Point(50, 55), cv::Scalar(0, 255, 0), 4);
        }
        if (MSB1 == 0 && MSB2 == 1) {
            cv::line(codeDirection, cv::Point(150, 150), cv::Point(250, 50), cv::Scalar(255, 0, 0), 4);
            cv::line(codeDirection, cv::Point(250, 50), cv::Point(245, 50), cv::Scalar(255, 0, 0), 4);
            cv::line(codeDirection, cv::Point(250, 50), cv::Point(250, 55), cv::Scalar(255, 0, 0), 4);
        }
        if (MSB1 == 0 && MSB2 == 0) {
            cv::line(codeDirection, cv::Point(150, 150), cv::Point(250, 250), cv::Scalar(0, 0, 255), 4);
            cv::line(codeDirection, cv::Point(250, 250), cv::Point(245, 250), cv::Scalar(0, 0, 255), 4);
            cv::line(codeDirection, cv::Point(250, 250), cv::Point(250, 245), cv::Scalar(0, 0, 255), 4);
        }
        if (MSB1 == 1 && MSB2 == 0) {
            cv::line(codeDirection, cv::Point(150, 150), cv::Point(50, 250), cv::Scalar(0, 128, 128), 4);
            cv::line(codeDirection, cv::Point(50, 250), cv::Point(55, 250), cv::Scalar(0, 128, 128), 4);
            cv::line(codeDirection, cv::Point(50, 250), cv::Point(50, 245), cv::Scalar(0, 128, 128), 4);
        }
        cv::imshow("code direction", codeDirection);
    }

    Eigen::ArrayXXd MegarenaThumbnail::getThumbnailArray() {
        Eigen::ArrayXXd meanWhiteDots = cumulWhiteDots / numberWhiteDots;
        return meanWhiteDots;
    }

    Eigen::ArrayXXd MegarenaThumbnail::getBackgroundForegroundArray() {
        Eigen::ArrayXXd meanWhiteDots = cumulWhiteDots / numberWhiteDots;
        Eigen::ArrayXXd meanBackDots = cumulBackgroundDots / numberBackgroundDots;

        Eigen::ArrayXXd fullThumbnail(2 * meanBackDots.rows() + 1, 2 * meanBackDots.cols() + 1);

        for (int row = 0; row < meanWhiteDots.rows() - 1; row++) {
            for (int col = 0; col < meanWhiteDots.cols() - 1; col++) {
                fullThumbnail(2 * row, 2 * col) = (meanBackDots(row, col) / meanWhiteDots(row, col));
                fullThumbnail(2 * row + 1, 2 * col) = ((meanBackDots(row, col) / meanWhiteDots(row, col)) + (meanBackDots(row + 1, col) / meanWhiteDots(row + 1, col))) / 2;
                fullThumbnail(2 * row, 2 * col + 1) = ((meanBackDots(row, col) / meanWhiteDots(row, col)) + (meanBackDots(row, col + 1) / meanWhiteDots(row, col + 1))) / 2;
                fullThumbnail(2 * row + 1, 2 * col + 1) = ((meanBackDots(row, col) / meanWhiteDots(row, col)) + (meanBackDots(row, col + 1) / meanWhiteDots(row, col + 1)) + (meanBackDots(row + 1, col) / meanWhiteDots(row + 1, col)) + (meanBackDots(row + 1, col + 1) / meanWhiteDots(row + 1, col + 1))) / 4;
                //fullThumbnail(2 * row + 1, 2 * col + 1) = meanBackDots(row, col);
                //fullThumbnail(2 * row, 2 * col + 1) = meanBackDots(row, col);
                //fullThumbnail(2 * row + 1, 2 * col) = meanBackDots(row, col);
            }
        }

        return fullThumbnail;
    }

    Eigen::VectorXd MegarenaThumbnail::getSequence1() {
        return sequence1;
    }

    Eigen::VectorXd MegarenaThumbnail::getSequence2() {
        return sequence2;
    }

    Eigen::VectorXd MegarenaThumbnail::getCodeOrientation() {
        return codeOrientation;
    }

    int MegarenaThumbnail::getMSB1() {
        return MSB1;
    }

    int MegarenaThumbnail::getMSB2() {
        return MSB2;
    }

    Eigen::ArrayXXd MegarenaThumbnail::getNumberWhiteDots() {
        return numberWhiteDots;
    }

    Eigen::ArrayXXd MegarenaThumbnail::getCumulWhiteDots() {
        return cumulWhiteDots;
    }

    Eigen::ArrayXXd MegarenaThumbnail::getNumberBackground() {
        return numberBackgroundDots;
    }

    Eigen::ArrayXXd MegarenaThumbnail::getCumulBackground() {
        return cumulBackgroundDots;
    }

    void MegarenaThumbnail::removeNanFromArray(Eigen::ArrayXXd& image) {
        for (int i = 0; i < image.rows(); i++) {
            for (int j = 0; j < image.cols(); j++) {
                if (std::isnan(image(i, j))) {
                    image(i, j) = 0;
                }
            }
        }
    }

    void MegarenaThumbnail::rotate270() {
        numberWhiteDots.transposeInPlace();
        numberWhiteDots.rowwise().reverseInPlace();
        cumulWhiteDots.transposeInPlace();
        cumulWhiteDots.rowwise().reverseInPlace();
        numberBackgroundDots.transposeInPlace();
        numberBackgroundDots.rowwise().reverseInPlace();
        cumulBackgroundDots.transposeInPlace();
        cumulBackgroundDots.rowwise().reverseInPlace();
        std::swap(quality1, quality2);
    }

    void MegarenaThumbnail::rotate180() {
        numberWhiteDots.reverseInPlace();
        cumulWhiteDots.reverseInPlace();
        numberBackgroundDots.reverseInPlace();
        cumulBackgroundDots.reverseInPlace();
    }

    void MegarenaThumbnail::rotate90() {
        numberWhiteDots.transposeInPlace();
        numberWhiteDots.colwise().reverseInPlace();
        cumulWhiteDots.transposeInPlace();
        cumulWhiteDots.colwise().reverseInPlace();
        numberBackgroundDots.transposeInPlace();
        numberBackgroundDots.colwise().reverseInPlace();
        cumulBackgroundDots.transposeInPlace();
        cumulBackgroundDots.colwise().reverseInPlace();
        std::swap(quality1, quality2);
    }
}
